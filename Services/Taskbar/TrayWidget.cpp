// SPDX-License-Identifier: BSD-2-Clause
#include "TrayWidget.h"
#include "Balloon.h"
#include "Look.h"
#include "NetworkApplet.h"

#include "RemoteMenu.h"
#include "RowLayout.h"
#include "StatusNotifier.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <functional>

namespace Vitre {

namespace {

class TrayIcon final : public QWidget {
public:
    TrayIcon(TrayItem& item, QWidget* parent)
        : QWidget(parent)
        , m_item(item)
    {
        setFixedSize(TrayCell());
        setProperty(TrayIconProperty, true);
    }

protected:
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        m_item.Icon().paint(&painter, PaintTrayCell(painter, *this, IsPressed(*this)));
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        // The panel's upper edge, so that menus don't cover it. In Windows 7 they open at
        // the pointer.
        auto const corner = HasSevenLook() ? event->globalPosition().toPoint() : BesideTaskbar(*this, mapToGlobal(QPoint(width(), IsVerticalBar() ? height() : 0)), {});
        if (event->button() == Qt::LeftButton)
            m_item.Activate(corner);
        else if (event->button() == Qt::RightButton)
            m_item.ShowMenu(corner);
        else if (event->button() == Qt::MiddleButton)
            m_item.SecondaryActivate(corner);
    }

    // It follows the press, which has already asked for the program's own menu.
    // Unhandled, it would open the taskbar's as well.
    void contextMenuEvent(QContextMenuEvent* event) override { event->accept(); }

    void wheelEvent(QWheelEvent* event) override
    {
        auto const delta = event->angleDelta();
        if (delta.y())
            m_item.Scroll(delta.y(), Qt::Vertical);
        else if (delta.x())
            m_item.Scroll(delta.x(), Qt::Horizontal);
    }

private:
    TrayItem& m_item;
};

class LentIcon final : public QWidget {
public:
    LentIcon(QPixmap picture, std::function<void()> clicked, QWidget* parent)
        : QWidget(parent)
        , m_clicked(std::move(clicked))
        , m_picture(std::move(picture))
    {
        setFixedSize(TrayCell());
        setProperty(TrayIconProperty, true);
    }

protected:
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(PaintTrayCell(painter, *this, IsPressed(*this)), m_picture);
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
            m_clicked();
    }
    void contextMenuEvent(QContextMenuEvent* event) override { event->accept(); }

private:
    std::function<void()> m_clicked;
    QPixmap m_picture;
};

}

// The network has an icon of ours. The program itself is still needed for passwords.
static bool IsShown(TrayItem const& item) { return item.IsVisible() && !(item.Program() == QLatin1String("nm-applet") && NetworkApplet::IsWanted()); }

// Windows 7 only shows those icons beside the clock that the user wants there.
static bool IsHidden(TrayItem const& item)
{
    if (!HasSevenLook())
        return false;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.GetBool("Taskbar", "ShowAllIcons").value_or(false))
        return false;
    return settings.Get("TrayIcons", item.Program().toStdString()).value_or("Hide") != "Show";
}

// The arrow that opens the others
class TrayArrow final : public QWidget {
public:
    explicit TrayArrow(TrayWidget& tray)
        : QWidget(&tray)
        , m_tray(tray)
    {
        setProperty("vitreRow", QStringLiteral("Own"));
        SetSize();
        setToolTip(TrayWidget::tr("Show hidden icons"));
        setAccessibleName(toolTip());
    }
    TrayOverflow* Popup() const { return m_popup; }
    void SetSize() { setFixedSize(HasSevenLook() && IsVerticalBar() ? QSize(14, 24) : TrayCell()); }

protected:
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const& skin = *ThemeWatcher::Instance().Current().GetSkin();
        bool const isOpen = m_popup && m_popup->isVisible();
        char const* const part = IsVerticalBar() ? "traynotifyvert::button" : "traynotifyhoriz::button";
        auto const size = skin.SizeOf(part);
        skin.Draw(canvas, { (width() - size.width) / 2, (height() - size.height) / 2, size.width, size.height }, part, isOpen ? 2 : underMouse() ? 1 : 0);
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        if (!m_popup) {
            m_popup = new TrayOverflow(this);
            // It may be open while programs come and go.
            auto& host = StatusNotifierHost::Instance();
            connect(&host, &StatusNotifierHost::ItemAdded, m_popup, [this] { m_popup->Refresh(m_tray.HiddenItems()); }, Qt::QueuedConnection);
            connect(&host, &StatusNotifierHost::ItemRemoved, m_popup, [this](TrayItem* item) {
                auto items = m_tray.HiddenItems();
                items.removeAll(item);
                m_popup->Refresh(items);
            });
        }
        if (!m_popup->isVisible())
            m_popup->SetItems(m_tray.HiddenItems());
        m_popup->ShowAbove(*this);
        update();
    }
    void contextMenuEvent(QContextMenuEvent* event) override { event->accept(); }

private:
    TrayWidget& m_tray;
    TrayOverflow* m_popup { nullptr };
};

static constexpr int s_cell = 32;
static constexpr int s_customize = 43;

TrayOverflow::TrayOverflow(QWidget* arrow)
    : GlassPopup(arrow, Qt::Popup, GlassKind::Window, 7)
    , m_customize(new GlassLink(tr("Customize..."), this))
{
    connect(m_customize, &GlassLink::Clicked, this, [this] {
        close();
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/NotificationAreaIcons") });
    });
}

void TrayOverflow::MakeIcons(QList<TrayItem*> const& items)
{
    qDeleteAll(m_icons);
    m_icons.clear();
    for (auto* item : items) {
        auto* icon = new TrayIcon(*item, this);
        icon->setFixedSize(s_cell, s_cell);
        icon->setToolTip(item->ToolTip());
        connect(item, &TrayItem::Changed, icon, [icon, item] {
            icon->setToolTip(item->ToolTip());
            icon->update();
        });
        connect(item, &TrayItem::MenuRequested, icon, [this](QString const& service, QString const& path, QPoint corner) { RemoteMenu::Popup(service, path, corner, this); });
        m_icons << icon;
    }
}

void TrayOverflow::SetItems(QList<TrayItem*> const& items)
{
    MakeIcons(items);
    m_columns = std::max(2, int(std::ceil(std::sqrt(double(items.size())))));
    m_rows = std::max(1, (int(items.size()) + m_columns - 1) / m_columns);
    SetContentSize({ m_columns * s_cell + 33, m_rows * s_cell + 14 + s_customize });
}

// One icon more or less while it is open
void TrayOverflow::Refresh(QList<TrayItem*> const& items)
{
    if (!isVisible()) {
        SetItems(items);
        return;
    }
    if (items.isEmpty()) {
        close();
        SetItems(items);
        return;
    }
    // It keeps its size, as a popup can't open again without a click. What doesn't fit
    // is there the next time.
    MakeIcons(items.first(std::min<qsizetype>(items.size(), m_columns * m_rows)));
    PlaceIcons();
    update();
}

void TrayOverflow::PlaceIcons()
{
    auto const content = ContentArea();
    int const left = content.x() + (content.width() - m_columns * s_cell) / 2;
    for (int i = 0; i < m_icons.size(); ++i) {
        m_icons[i]->move(left + i % m_columns * s_cell, content.y() + 7 + i / m_columns * s_cell);
        m_icons[i]->show();
    }
}

void TrayOverflow::showEvent(QShowEvent* event)
{
    auto const content = ContentArea();
    PlaceIcons();
    m_customize->move(content.x() + (content.width() - m_customize->width()) / 2, content.bottom() + 1 - (s_customize + m_customize->height()) / 2);
    GlassPopup::showEvent(event);
}

void TrayOverflow::hideEvent(QHideEvent* event)
{
    GlassPopup::hideEvent(event);
    parentWidget()->update();
}

void TrayOverflow::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, HasVistaLook() ? QColor(Qt::white) : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]));
    DrawLinkArea(painter, content, s_customize);
}

QList<TrayItem*> TrayWidget::HiddenItems() const
{
    QList<TrayItem*> items;
    for (auto* item : StatusNotifierHost::Instance().Items()) {
        if (IsShown(*item) && IsHidden(*item))
            items << item;
    }
    return items;
}

TrayWidget::TrayWidget(QWidget* parent)
    : QWidget(parent)
    , m_layout(new RowLayout(this))
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(HasSevenLook() ? 0 : 2);
    m_arrow = new TrayArrow(*this);
    m_layout->addWidget(m_arrow);
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        m_layout->setSpacing(HasSevenLook() ? 0 : 2);
        UpdateSizes();
        UpdateVisibility();
    });
    auto& host = StatusNotifierHost::Instance();
    connect(&host, &StatusNotifierHost::ItemAdded, this, &TrayWidget::Add);
    connect(&host, &StatusNotifierHost::ItemRemoved, this, [this](TrayItem* item) {
        delete m_icons.take(item);
        UpdateVisibility();
    });
    for (auto* item : host.Items())
        Add(item);
    UpdateVisibility();
    auto bus = QDBusConnection::sessionBus();
    bus.unregisterObject(QStringLiteral("/Tray")); // of one on a screen that is gone
    bus.registerObject(QStringLiteral("/Tray"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    bus.registerService(QStringLiteral("org.vitre32.Taskbar"));
}

void TrayWidget::Add(TrayItem* item)
{
    auto* icon = new TrayIcon(*item, this);
    m_icons.insert(item, icon);
    m_layout->addWidget(icon);
    auto const update = [this, item, icon] {
        icon->setToolTip(item->ToolTip());
        icon->update();
        UpdateVisibility();
    };
    update();
    connect(item, &TrayItem::Changed, icon, update);
    connect(item, &TrayItem::MenuRequested, icon,
        [this, item](QString const& service, QString const& path, QPoint corner) {
            if (!IsHidden(*item)) // or the popup with the others opens it
                RemoteMenu::Popup(service, path, corner, window());
        });
}

int TrayWidget::PlaceOf(QString const& program, QString const& name, uint process) const
{
    for (auto it = m_icons.begin(); process && it != m_icons.end(); ++it) {
        if (IsShown(*it.key()) && it.key()->Process() == process)
            return PlaceInTray(IsHidden(*it.key()) ? *m_arrow : *it.value());
    }
    for (auto const& wanted : { program, name }) {
        // "org.kde.kdeconnect" and "KDE Connect" are the same.
        auto const plain = [](QString text) { return text.section(QLatin1Char('.'), -1).remove(QLatin1Char(' ')).remove(QLatin1Char('-')).toLower(); };
        auto const other = plain(wanted);
        if (other.size() < 3)
            continue;
        for (auto it = m_icons.begin(); it != m_icons.end(); ++it) {
            auto const own = plain(it.key()->Program());
            if (IsShown(*it.key()) && own.size() >= 3 && (own.contains(other) || other.contains(own)))
                return PlaceInTray(IsHidden(*it.key()) ? *m_arrow : *it.value());
        }
    }
    return -1;
}

int TrayWidget::PlaceNow(QWidget& icon) const
{
    // Before the event loop would do so
    icon.show();
    for (auto* widget = icon.parentWidget(); widget; widget = widget->parentWidget()) {
        if (auto* layout = widget->layout())
            layout->invalidate();
    }
    if (auto* layout = window()->layout())
        layout->activate();
    return PlaceInTray(icon);
}

int TrayWidget::LendIcon(uint notification, QString const& program, QByteArray const& picture)
{
    TakeBack(notification);
    for (auto& lent : m_lent) {
        if (lent.program == program) {
            lent.notifications << notification;
            return PlaceNow(*lent.icon);
        }
    }
    QPixmap shown;
    if (picture.size() > 1000000 || !shown.loadFromData(picture, "PNG"))
        shown = QIcon::fromTheme(QStringLiteral("dialog-information")).pixmap(16, 16);
    auto* icon = new LentIcon(shown, [this, program] {
        for (auto const& lent : std::as_const(m_lent)) {
            if (lent.program == program)
                Q_EMIT LentIconClicked(lent.notifications.last());
        }
    }, this);
    icon->setToolTip(program);
    m_lent << Lent { program, { notification }, icon };
    // Those that stay keep their places next to the clock.
    m_layout->insertWidget(1, icon);
    UpdateVisibility();
    return PlaceNow(*icon);
}

void TrayWidget::TakeBack(uint notification)
{
    for (int i = 0; i < m_lent.size(); ++i) {
        if (!m_lent[i].notifications.removeOne(notification))
            continue;
        if (m_lent[i].notifications.isEmpty())
            m_lent.takeAt(i).icon->deleteLater();
        UpdateVisibility();
        return;
    }
}

void TrayWidget::UpdateSizes()
{
    for (auto* icon : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        icon->setFixedSize(TrayCell());
    m_arrow->SetSize();
}

QStringList TrayWidget::Programs() const
{
    QStringList programs;
    for (auto const* item : StatusNotifierHost::Instance().Items()) {
        if (IsShown(*item))
            programs << item->Program() + QLatin1Char('\n') + item->ToolTip().section(QLatin1Char('\n'), 0, 0);
    }
    return programs;
}

void TrayWidget::UpdateVisibility()
{
    bool hasHidden = false;
    for (auto it = m_icons.begin(); it != m_icons.end(); ++it) {
        bool const isHidden = IsHidden(*it.key());
        it.value()->setVisible(IsShown(*it.key()) && !isHidden);
        hasHidden = hasHidden || (IsShown(*it.key()) && isHidden);
    }
    m_arrow->setVisible(hasHidden);
    // An empty widget would still get the layout's spacing.
    setVisible(!m_lent.isEmpty() || std::any_of(m_icons.keyBegin(), m_icons.keyEnd(), [](auto const* item) { return IsShown(*item); }));
}

}

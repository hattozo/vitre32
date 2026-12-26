// SPDX-License-Identifier: BSD-2-Clause
#include "TrayWidget.h"
#include "Balloon.h"
#include "Look.h"
#include "NetworkApplet.h"

#include "RemoteMenu.h"
#include "RowLayout.h"
#include "StatusNotifier.h"

#include <LibVitreCore/XdgPaths.h>

#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <functional>

namespace Vitre {

namespace {

class TrayIcon final : public QWidget {
public:
    TrayIcon(TrayItem& item, QWidget* parent)
        : QWidget(parent)
        , m_item(item)
    {
        setFixedSize(16, 16);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        m_item.Icon().paint(&painter, rect());
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        // The panel's upper edge, so that menus don't cover it.
        auto const corner = BesideTaskbar(*this, mapToGlobal(QPoint(width(), IsVerticalBar() ? height() : 0)), {});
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
        setFixedSize(16, 16);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(rect(), m_picture);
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

TrayWidget::TrayWidget(QWidget* parent)
    : QWidget(parent)
    , m_layout(new RowLayout(this))
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(XdgPaths::IsSince("7") ? 8 : 2);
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
        icon->setVisible(IsShown(*item));
        icon->update();
        UpdateVisibility();
    };
    update();
    connect(item, &TrayItem::Changed, icon, update);
    connect(item, &TrayItem::MenuRequested, icon,
        [this](QString const& service, QString const& path, QPoint corner) { RemoteMenu::Popup(service, path, corner, window()); });
}

int TrayWidget::PlaceOf(QString const& program, QString const& name, uint process) const
{
    for (auto it = m_icons.begin(); process && it != m_icons.end(); ++it) {
        if (IsShown(*it.key()) && it.key()->Process() == process)
            return PlaceInTray(*it.value());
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
                return PlaceInTray(*it.value());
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
    m_layout->insertWidget(0, icon);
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

void TrayWidget::UpdateVisibility()
{
    // An empty widget would still get the layout's spacing.
    setVisible(!m_lent.isEmpty() || std::any_of(m_icons.keyBegin(), m_icons.keyEnd(), [](auto const* item) { return IsShown(*item); }));
}

}

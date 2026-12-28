// SPDX-License-Identifier: BSD-2-Clause
#include "TrayWidget.h"
#include <LibVitreTheme/StylePainter.h>
#include "Balloon.h"
#include "Look.h"
#include "NetworkApplet.h"

#include "RemoteMenu.h"
#include "RowLayout.h"
#include "StatusNotifier.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/LayerShell.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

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

// Windows 7 only shows those icons beside the clock that the user wants there. Those of
// the system are there unless the user has put them into the box.
static bool IsHidden(ConfigFile const& settings, QString const& id, bool isOwn)
{
    if (!HasSevenLook() || settings.GetBool("Taskbar", "ShowAllIcons").value_or(false))
        return false;
    return settings.Get("TrayIcons", id.toStdString()).value_or(isOwn ? "Show" : "Hide") != "Show";
}

// In Windows XP, the icons are hidden where they are.
static bool HidesInPlace() { return XdgPaths::Edition() == "XP"; }

// How long an icon has to be left alone before it is hidden there, in milliseconds
static qint64 PatienceOfXp()
{
    static qint64 const time = qEnvironmentVariableIsSet("VITRE_TEST_TRAY_SECONDS") ? qEnvironmentVariableIntValue("VITRE_TEST_TRAY_SECONDS") * 1000 : qint64(6) * 60 * 60 * 1000;
    return time;
}

static ConfigFile Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }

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
    // Or closes it
    void Open(bool hasRoom)
    {
        if (HidesInPlace()) {
            m_tray.Expand(!m_tray.IsExpanded());
            return;
        }
        if (!m_popup)
            m_popup = new TrayOverflow(this, m_tray);
        if (!m_popup->isVisible())
            m_popup->Fill(hasRoom);
        m_popup->ShowAbove(*this);
        update();
    }
    static bool HasPicture()
    {
        auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
        return skin && skin->Has("traynotifyhoriz::button");
    }
    void SetSize() { setFixedSize(HidesInPlace() ? HasPicture() ? QSize(19, 20) : QSize(14, 18) : HasSevenLook() && IsVerticalBar() ? QSize(14, 24) : TrayCell()); }

protected:
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QtCanvas canvas(painter);
        if (HidesInPlace()) {
            PaintLikeXp(painter, canvas);
            return;
        }
        auto const& skin = *ThemeWatcher::Instance().Current().GetSkin();
        bool const isOpen = m_popup && m_popup->isVisible();
        char const* const part = IsVerticalBar() ? "traynotifyvert::button" : "traynotifyhoriz::button";
        auto const size = skin.SizeOf(part);
        skin.Draw(canvas, { (width() - size.width) / 2, (height() - size.height) / 2, size.width, size.height }, part, isOpen ? 2 : underMouse() ? 1 : 0);
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
            Open(false);
    }

    void contextMenuEvent(QContextMenuEvent* event) override { event->accept(); }

private:
    void PaintLikeXp(QPainter& painter, QtCanvas& canvas)
    {
        auto const& theme = ThemeWatcher::Instance().Current();
        bool const isOpen = m_tray.IsExpanded();
        int const state = underMouse() ? QGuiApplication::mouseButtons() & Qt::LeftButton ? 2 : 1 : 0;
        if (HasPicture()) {
            theme.GetSkin()->Draw(canvas, FromQRect(rect()), isOpen ? "traynotifyhorizopen::button" : "traynotifyhoriz::button", state);
            return;
        }
        if (state)
            StylePainter::DrawFrame(canvas, FromQRect(rect()), theme, state == 2 ? FrameStyle::SunkenPanel : FrameStyle::RaisedPanel);
        // Two angles beside each other
        painter.setPen(ToQColor(theme[ColorRole::ButtonText]));
        for (int const from : { 3, 7 }) {
            for (int step = 0; step < 4; ++step) {
                int const x = from + (isOpen ? 3 - step : step);
                painter.drawPoint(x, height() / 2 - step);
                painter.drawPoint(x, height() / 2 + step);
            }
        }
    }
    TrayWidget& m_tray;
    TrayOverflow* m_popup { nullptr };
};

static constexpr int s_cell = 32;
static constexpr int s_customize = 43;
static constexpr QSize s_picture(16, 16);

// The sign for where an icon will be, which looks like a large "I"
static void DrawMark(QPainter& painter, int middle, int top, int height, QColor const& color)
{
    painter.fillRect(middle - 3, top, 6, 1, color);
    painter.fillRect(middle - 2, top + 1, 4, 1, color);
    painter.fillRect(middle - 1, top + 2, 2, height - 4, color);
    painter.fillRect(middle - 2, top + height - 2, 4, 1, color);
    painter.fillRect(middle - 3, top + height - 1, 6, 1, color);
}

// Its corner is where the pointer is.
static void DrawDragged(QPainter& painter, QPixmap const& picture, QPoint pointer)
{
    painter.setOpacity(0.5);
    painter.drawPixmap(pointer - QPoint(s_picture.width(), s_picture.height()), picture);
    painter.setOpacity(1);
}

// Above the icons of the box, while one is dragged
class TrayOverflow::Marks final : public QWidget {
public:
    explicit Marks(QWidget* parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }
    QPixmap picture;
    QPoint pointer;
    QPoint mark; // its upper end
    bool hasMark { false };

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (hasMark)
            DrawMark(painter, mark.x(), mark.y(), s_cell, Qt::black);
        DrawDragged(painter, picture, pointer);
    }
};

TrayOverflow::TrayOverflow(QWidget* arrow, TrayWidget& tray)
    : GlassPopup(arrow, Qt::Popup, GlassKind::Window, 7)
    , m_tray(tray)
    , m_customize(new GlassLink(tr("Customize..."), this))
    , m_marks(new Marks(this))
{
    connect(m_customize, &GlassLink::Clicked, this, [this] {
        close();
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/NotificationAreaIcons") });
    });
}

TrayOverflow::~TrayOverflow() { Clear(); }

void TrayOverflow::Clear()
{
    for (auto* icon : std::exchange(m_icons, {})) {
        if (!m_tray.IsOwn(*icon))
            delete icon;
        else if (icon->parentWidget() == this) // it may have left for a notification
            m_tray.TakeHome(*icon);
    }
}

QList<void const*> TrayOverflow::Shown(QList<TrayEntry> const& entries)
{
    QList<void const*> all;
    for (auto const& entry : entries)
        all << (entry.item ? static_cast<void const*>(entry.item) : entry.icon);
    return all;
}

void TrayOverflow::MakeIcons(QList<TrayEntry> const& entries)
{
    Clear();
    for (auto const& entry : entries) {
        if (!entry.item) {
            // That of the system itself moves here meanwhile.
            entry.icon->setProperty(InBoxProperty, true);
            entry.icon->setParent(this);
            entry.icon->setMinimumSize(0, 0);
            entry.icon->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
            entry.icon->setFixedSize(s_cell, s_cell);
            m_icons << entry.icon;
            continue;
        }
        auto* item = entry.item;
        auto* icon = new TrayIcon(*item, this);
        icon->setProperty(TrayIdProperty, entry.id);
        icon->setFixedSize(s_cell, s_cell);
        icon->setToolTip(item->ToolTip());
        connect(item, &TrayItem::Changed, icon, [icon, item] {
            icon->setToolTip(item->ToolTip());
            icon->update();
        });
        connect(item, &TrayItem::MenuRequested, icon, [this](QString const& service, QString const& path, QPoint corner) { RemoteMenu::Popup(service, path, corner, this); });
        m_icons << icon;
    }
    m_marks->raise();
}

void TrayOverflow::Fill(bool hasRoom)
{
    auto const entries = m_tray.Hidden();
    MakeIcons(entries);
    m_shown = Shown(entries);
    int const count = int(entries.size()) + (hasRoom ? 1 : 0);
    m_columns = std::max(2, int(std::ceil(std::sqrt(double(count)))));
    m_rows = std::max(1, (count + m_columns - 1) / m_columns);
    SetContentSize({ m_columns * s_cell + 33, m_rows * s_cell + 14 + s_customize });
}

// One icon more or less while it is open
void TrayOverflow::Refresh()
{
    if (!isVisible())
        return;
    auto const entries = m_tray.Hidden();
    if (entries.isEmpty()) {
        close();
        return;
    }
    // One that is pressed must not go away for nothing.
    auto const shown = Shown(entries);
    if (shown == m_shown)
        return;
    // It keeps its size, as a popup can't open again without a click. What doesn't fit
    // is there the next time.
    m_shown = shown;
    MakeIcons(entries.first(std::min<qsizetype>(entries.size(), m_columns * m_rows)));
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
    m_marks->setGeometry(rect());
}

QRect TrayOverflow::Frame() const { return { mapToGlobal(ContentArea().topLeft()), ContentArea().size() }; }

QList<QRect> TrayOverflow::Places() const
{
    QList<QRect> places;
    for (auto const* icon : m_icons)
        places << QRect(icon->mapToGlobal(QPoint(0, 0)), icon->size());
    return places;
}

void TrayOverflow::ShowDrag(QPixmap const& picture, QPoint pointer, int mark)
{
    m_marks->setVisible(!picture.isNull());
    m_marks->picture = picture;
    m_marks->pointer = mapFromGlobal(pointer);
    m_marks->hasMark = mark >= 0;
    if (mark >= 0 && m_icons.isEmpty()) {
        m_marks->mark = ContentArea().topLeft() + QPoint((ContentArea().width() - m_columns * s_cell) / 2, 7);
    } else if (mark >= 0) {
        // At the end of a row rather than at the beginning of an empty one
        bool const isLast = mark >= m_icons.size();
        auto const place = m_icons[isLast ? m_icons.size() - 1 : mark]->geometry();
        m_marks->mark = isLast ? place.topRight() + QPoint(1, 0) : place.topLeft();
    }
    m_marks->update();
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
    m_marks->hide();
    parentWidget()->update();
}

void TrayOverflow::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, HasVistaLook() ? QColor(Qt::white) : ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]));
    DrawLinkArea(painter, content, s_customize);
}

// Moves an icon with the pointer, whose button stays pressed. A copy of it follows, and a
// mark shows where it will be. Half a second above the arrow opens the box. All of this is
// as in the original.
class TrayDrag final : public QObject {
public:
    TrayDrag(TrayWidget& tray, QWidget& icon, QPoint pointer)
        : m_tray(tray)
        , m_id(icon.property(TrayIdProperty).toString())
    {
        // Only the picture, without the light behind it
        IsTrayIconDragged = true;
        QPixmap all(icon.size());
        all.fill(Qt::transparent);
        icon.render(&all, {}, {}, QWidget::DrawChildren);
        m_picture = all.copy(QRect(QPoint((icon.width() - s_picture.width()) / 2, (icon.height() - s_picture.height()) / 2), s_picture));

        m_cover = std::make_unique<Cover>(*this);
        auto* screen = tray.window()->screen();
        m_cover->resize(screen->size());
        LayerOptions options;
        options.screen = screen;
        options.layer = LayerOptions::Layer::Overlay;
        options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        options.exclusiveZone = -1;
        options.keyboard = LayerOptions::Keyboard::None;
        options.name = QStringLiteral("dragging");
        if (MakeLayerSurface(*m_cover, options))
            m_cover->show();
        m_wait.setSingleShot(true);
        m_wait.setInterval(500);
        connect(&m_wait, &QTimer::timeout, this, [this] {
            if (auto* box = m_tray.Arrow().Popup(); !box || !box->isVisible())
                m_tray.Arrow().Open(true);
            Move(m_pointer);
        });
        qApp->installEventFilter(this);
        Move(pointer);
    }
    ~TrayDrag() override
    {
        qApp->removeEventFilter(this);
        IsTrayIconDragged = false;
        if (auto* box = m_tray.Arrow().Popup())
            box->ShowDrag({}, {}, -1);
        m_tray.Arrow().setAttribute(Qt::WA_UnderMouse, false);
        m_tray.Arrow().update();
    }

protected:
    // Whatever gets them, as the box takes them once it is open
    bool eventFilter(QObject* object, QEvent* event) override
    {
        switch (event->type()) {
        case QEvent::MouseMove:
            if (object->isWidgetType())
                Move(static_cast<QMouseEvent*>(event)->globalPosition().toPoint());
            return object->isWidgetType();
        case QEvent::MouseButtonPress:
        case QEvent::ContextMenu:
        case QEvent::Wheel:
            return true;
        case QEvent::MouseButtonRelease:
            if (!object->isWidgetType())
                return false;
            if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
                Finish(true);
            return true;
        case QEvent::ShortcutOverride:
        case QEvent::KeyPress:
            if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
                Finish(false);
            return true;
        default:
            return false;
        }
    }

private:
    class Cover final : public QWidget {
    public:
        explicit Cover(TrayDrag& drag)
            : QWidget(nullptr, Qt::ToolTip) // or Qt would close the box
            , m_drag(drag)
        {
            setAttribute(Qt::WA_TranslucentBackground);
            setAttribute(Qt::WA_ShowWithoutActivating);
            setWindowFlag(Qt::WindowTransparentForInput);
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            if (!m_drag.m_mark.isNull()) {
                auto const area = QRect(mapFromGlobal(m_drag.m_mark.topLeft()), m_drag.m_mark.size());
                QColor const color(51, 153, 255, 77);
                if (area.width() <= area.height())
                    DrawMark(painter, area.x(), area.y(), area.height(), color);
            }
            DrawDragged(painter, m_drag.m_picture, mapFromGlobal(m_drag.m_pointer));
        }

    private:
        TrayDrag& m_drag;
    };

    // Before which one, by the nearest and the half of it
    static int PlaceAt(QList<QRect> const& places, QPoint pointer)
    {
        int best = 0;
        int distance = std::numeric_limits<int>::max();
        for (int i = 0; i < places.size(); ++i) {
            auto const away = pointer - places[i].center();
            if (int const now = away.x() * away.x() + away.y() * away.y(); now < distance) {
                distance = now;
                best = away.x() > 0 ? i + 1 : i;
            }
        }
        return best;
    }

    void Move(QPoint pointer)
    {
        m_pointer = pointer;
        auto& arrow = m_tray.Arrow();
        auto* box = arrow.Popup() && arrow.Popup()->isVisible() ? arrow.Popup() : nullptr;
        auto const places = m_tray.Places();
        QRect const overArrow(arrow.mapToGlobal(QPoint(0, 0)), arrow.size());
        // From the edge of the screen to the other side of the taskbar
        QRect tray = QRect(m_tray.mapToGlobal(QPoint(0, 0)), m_tray.size());
        bool const isOverArrow = arrow.isVisible() && overArrow.contains(pointer);
        bool const isInBox = box && box->Frame().contains(pointer);
        bool const isInTray = !isInBox && !isOverArrow && tray.contains(pointer);
        if (!isOverArrow)
            m_wait.stop();
        else if (!m_wait.isActive() && !box)
            m_wait.start();

        m_target = isInTray ? Target::Tray : box || isOverArrow ? Target::Box : Target::None;
        m_place = isInTray ? PlaceAt(places, pointer) : !box ? 0 : isOverArrow ? int(box->Places().size()) : PlaceAt(box->Places(), pointer);
        m_mark = {};
        if (isInTray && !places.isEmpty()) {
            bool const isLast = m_place >= places.size();
            auto const& near = places[isLast ? places.size() - 1 : m_place];
            m_mark = QRect(isLast ? near.right() + 1 : near.left(), near.top(), 1, near.height());
        }
        if (box)
            box->ShowDrag(m_picture, pointer, m_target == Target::Box ? m_place : -1);
        m_cover->update();
    }

    void Finish(bool drops)
    {
        qApp->removeEventFilter(this);
        m_wait.stop();
        auto const target = drops ? m_target : Target::None;
        if (target == Target::Box && !(m_tray.Arrow().Popup() && m_tray.Arrow().Popup()->isVisible()))
            m_place = int(m_tray.Hidden().size());
        if (target != Target::None)
            m_tray.Drop(m_id, target == Target::Box, m_place);
        if (auto* box = m_tray.Arrow().Popup(); box && target != Target::Box)
            box->hide();
        QMetaObject::invokeMethod(&m_tray, &TrayWidget::EndDrag, Qt::QueuedConnection); // which deletes this
        m_cover->hide();
    }

    enum class Target { None, Tray, Box };
    TrayWidget& m_tray;
    QString const m_id;
    QPixmap m_picture;
    std::unique_ptr<Cover> m_cover;
    QTimer m_wait;
    QPoint m_pointer;
    QRect m_mark; // in the tray
    Target m_target { Target::None };
    int m_place { 0 };
};

static QPointer<TrayWidget> s_tray;

TrayWidget* TrayWidget::Instance() { return s_tray; }

TrayWidget::TrayWidget(QWidget* parent)
    : QWidget(parent)
    , m_layout(new RowLayout(this))
    , m_store(new QWidget(this))
{
    s_tray = this;
    m_store->hide();
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(HasSevenLook() ? 0 : 2);
    m_arrow = new TrayArrow(*this);
    m_layout->addWidget(m_arrow);
    LoadOrder();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] {
        m_layout->setSpacing(HasSevenLook() ? 0 : 2);
        LoadOrder();
        UpdateSizes();
        UpdateVisibility();
        Q_EMIT ArrowChanged(); // its size may have changed
    });
    if (HidesInPlace()) {
        m_collapse.setSingleShot(true);
        m_collapse.setInterval(3000);
        connect(&m_collapse, &QTimer::timeout, this, [this] {
            // Not under an open menu
            QApplication::activePopupWidget() ? m_collapse.start() : Expand(false);
        });
        auto* minute = new QTimer(this);
        connect(minute, &QTimer::timeout, this, &TrayWidget::UpdateVisibility);
        minute->start(int(std::min<qint64>(60000, std::max<qint64>(500, PatienceOfXp() / 2))));
    }
    auto& host = StatusNotifierHost::Instance();
    connect(&host, &StatusNotifierHost::ItemAdded, this, &TrayWidget::Add);
    connect(&host, &StatusNotifierHost::ItemRemoved, this, [this](TrayItem* item) {
        auto* icon = m_icons.take(item);
        m_items.removeAll(item);
        m_arranged.removeAll(icon);
        delete icon;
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

TrayWidget::~TrayWidget() { m_drag.reset(); }

void TrayWidget::Expand(bool is)
{
    if (is == m_isExpanded)
        return;
    m_isExpanded = is;
    if (is && !underMouse())
        m_collapse.start();
    UpdateVisibility();
    m_arrow->update();
}

void TrayWidget::enterEvent(QEnterEvent* event)
{
    m_collapse.stop();
    QWidget::enterEvent(event);
}

void TrayWidget::leaveEvent(QEvent* event)
{
    if (m_isExpanded)
        m_collapse.start();
    QWidget::leaveEvent(event);
}

bool TrayWidget::IsInactive(QString const& id) const
{
    return QDateTime::currentMSecsSinceEpoch() - m_lastUse.value(id, 0) > PatienceOfXp();
}

bool TrayWidget::IsHidden(ConfigFile const& settings, TrayEntry const& entry) const
{
    if (!HidesInPlace())
        return Vitre::IsHidden(settings, entry.id, !entry.item);
    if (!settings.GetBool("Taskbar", "HideInactive").value_or(true))
        return false;
    auto const wish = settings.Get("TrayIcons", entry.id.toStdString()).value_or("Auto");
    return wish == "Hide" || (wish != "Show" && IsInactive(entry.id));
}

void TrayWidget::Add(TrayItem* item)
{
    auto* icon = new TrayIcon(*item, this);
    m_lastUse[item->Program()] = QDateTime::currentMSecsSinceEpoch();
    icon->installEventFilter(this);
    m_icons.insert(item, icon);
    m_items << item;
    m_layout->addWidget(icon);
    auto const update = [this, item, icon] {
        icon->setProperty(TrayIdProperty, item->Program());
        icon->setToolTip(item->ToolTip());
        icon->update();
        UpdateVisibility();
    };
    update();
    connect(item, &TrayItem::Changed, icon, update);
    connect(item, &TrayItem::MenuRequested, icon,
        [item, icon, this](QString const& service, QString const& path, QPoint corner) {
            if (!icon->isHidden()) // or the box opens it
                RemoteMenu::Popup(service, path, corner, window());
        });
}

void TrayWidget::AddOwn(char const* id, QWidget* widget)
{
    auto const name = QString::fromLatin1(id);
    m_lastUse[name] = QDateTime::currentMSecsSinceEpoch();
    widget->setProperty(TrayIdProperty, name);
    m_own.insert(name, widget);
    m_ownOrder << name;
    // It knows itself whether it is there. Being added must not change that.
    bool const isGone = widget->isHidden();
    m_layout->addWidget(widget);
    widget->setVisible(!isGone);
    widget->installEventFilter(this);
    UpdateVisibility();
}

bool TrayWidget::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::MouseButtonPress)
        m_lastUse[object->property(TrayIdProperty).toString()] = QDateTime::currentMSecsSinceEpoch();
    if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)
        // Moving one into the box or out of it causes these, too, so look afterwards.
        QMetaObject::invokeMethod(this, [this] {
            if (OwnThere() != m_ownThere)
                UpdateVisibility(); }, Qt::QueuedConnection);
    return QWidget::eventFilter(object, event);
}

// Those of the system that have something to show now
QStringList TrayWidget::OwnThere() const
{
    QStringList there;
    for (auto const& id : m_ownOrder) {
        if (!m_own.value(id)->isHidden())
            there << id;
    }
    return there;
}

// The names have no comma, but nobody promises that.
static QString Encoded(QString name) { return name.replace(QLatin1Char('%'), QLatin1String("%25")).replace(QLatin1Char(','), QLatin1String("%2C")); }

void TrayWidget::LoadOrder()
{
    m_order.clear();
    if (XdgPaths::IsSince("7")) {
        for (auto const& name : QString::fromStdString(Settings().Get("Taskbar", "TrayOrder").value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts))
            m_order << QString(name).replace(QLatin1String("%2C"), QLatin1String(",")).replace(QLatin1String("%25"), QLatin1String("%"));
    }
}

QList<TrayEntry> TrayWidget::InOrder() const
{
    QList<TrayEntry> entries;
    bool const isSeven = XdgPaths::IsSince("7");
    // The newest is at the left there, and before at the right.
    for (auto* item : m_items) {
        if (!IsShown(*item))
            continue;
        TrayEntry const entry { item->Program(), item, m_icons.value(item) };
        isSeven ? entries.prepend(entry) : entries.append(entry);
    }
    for (auto const& id : m_ownOrder) {
        if (auto* widget = m_own.value(id); !widget->isHidden())
            entries << TrayEntry { id, nullptr, widget };
    }
    if (m_order.isEmpty())
        return entries;
    // New programs stay at the left, and one of the system's at the right.
    std::ranges::stable_sort(entries, {}, [this](TrayEntry const& entry) {
        auto const place = m_order.indexOf(entry.id);
        return place >= 0 ? int(place) : entry.item ? -1 : int(m_order.size());
    });
    return entries;
}

QList<TrayEntry> TrayWidget::Hidden() const
{
    auto const settings = Settings();
    QList<TrayEntry> hidden;
    for (auto const& entry : InOrder()) {
        if (IsHidden(settings, entry))
            hidden.prepend(entry); // as there, the newest is the last one
    }
    return hidden;
}

QList<TrayEntry> TrayWidget::Shown() const
{
    auto const settings = Settings();
    auto entries = InOrder();
    entries.removeIf([&](TrayEntry const& entry) { return IsHidden(settings, entry); });
    return entries;
}

QList<QRect> TrayWidget::Places() const
{
    QList<QRect> places;
    for (auto const& entry : Shown())
        places << QRect(entry.icon->mapToGlobal(QPoint(0, 0)), entry.icon->size());
    return places;
}

void TrayWidget::TakeHome(QWidget& widget)
{
    bool const isGone = widget.isHidden();
    widget.setProperty(InBoxProperty, false);
    widget.setMinimumSize(0, 0);
    widget.setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    if (widget.sizeHint() == TrayCell() || widget.property(TrayIdProperty) != QLatin1String("Vitre32.Volume"))
        widget.setFixedSize(TrayCell());
    widget.setParent(m_store);
    widget.setVisible(!isGone);
}

bool TrayWidget::BeginDrag(QWidget& icon, QPoint pointer)
{
    if (m_drag || !HasSevenLook() || icon.property(TrayIdProperty).toString().isEmpty())
        return false;
    m_drag = std::make_unique<TrayDrag>(*this, icon, pointer);
    return true;
}

void TrayWidget::EndDrag()
{
    m_drag.reset();
    UpdateVisibility();
}

void TrayWidget::Drop(QString const& id, bool isInBox, int place)
{
    auto const names = [](QList<TrayEntry> const& entries) {
        QStringList all;
        for (auto const& entry : entries)
            all << entry.id;
        return all;
    };
    auto const there = names(isInBox ? Hidden() : Shown());
    // All of them, with those that aren't running
    auto order = m_order;
    auto const all = names(InOrder());
    for (auto it = all.rbegin(); it != all.rend(); ++it) { // so that new ones keep their order
        if (!m_own.contains(*it) && !order.contains(*it))
            order.prepend(*it);
    }
    for (auto const& name : all) {
        if (!order.contains(name))
            order << name;
    }
    for (auto const& name : std::as_const(m_ownOrder)) {
        if (!order.contains(name))
            order << name;
    }
    if (there.value(place) != id) {
        auto others = there;
        others.removeAll(id);
        auto const next = place < there.size() ? there[place] : QString();
        order.removeAll(id);
        order.removeDuplicates();
        // The box begins with what is at the right in the order.
        if (!next.isEmpty())
            order.insert(order.indexOf(next) + (isInBox ? 1 : 0), id);
        else if (!others.isEmpty())
            order.insert(order.indexOf(others.last()) + (isInBox ? 0 : 1), id);
        else
            order.prepend(id);
    }
    m_order = order;
    auto settings = Settings();
    QStringList encoded;
    for (auto const& name : std::as_const(m_order))
        encoded << Encoded(name);
    settings.Set("Taskbar", "TrayOrder", encoded.join(QLatin1Char(',')).toStdString());
    settings.Set("TrayIcons", id.toStdString(), isInBox ? "Hide" : "Show");
    settings.Save(XdgPaths::SettingsFile());
    UpdateVisibility();
}

TrayEntry TrayWidget::Find(QString const& program, QString const& name, uint process) const
{
    auto const entries = InOrder();
    for (auto const& entry : entries) {
        if (entry.id == program)
            return entry;
    }
    for (auto const& entry : entries) {
        if (process && entry.item && entry.item->Process() == process)
            return entry;
    }
    for (auto const& wanted : { program, name }) {
        // "org.kde.kdeconnect" and "KDE Connect" are the same.
        auto const plain = [](QString text) { return text.section(QLatin1Char('.'), -1).remove(QLatin1Char(' ')).remove(QLatin1Char('-')).toLower(); };
        auto const other = plain(wanted);
        if (other.size() < 3)
            continue;
        for (auto const& entry : entries) {
            auto const own = plain(entry.id);
            if (entry.item && own.size() >= 3 && (own.contains(other) || other.contains(own)))
                return entry;
        }
    }
    return {};
}

int TrayWidget::ShowFor(uint notification, QString const& program, QString const& name, uint process)
{
    auto const entry = Find(program, name, process);
    if (!entry.icon) {
        m_shownFor.remove(notification);
        return -1;
    }
    m_shownFor.insert(notification, entry.id);
    UpdateVisibility();
    return PlaceNow(*entry.icon);
}

int TrayWidget::PlaceNow(QWidget& icon) const
{
    // Before the event loop would do so
    icon.show();
    QList<QLayout*> layouts; // the outer ones first
    for (auto* widget = icon.parentWidget(); widget; widget = widget->parentWidget()) {
        if (auto* layout = widget->layout()) {
            layout->invalidate();
            layouts.prepend(layout);
        }
    }
    for (auto* layout : std::as_const(layouts))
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
    if (m_shownFor.remove(notification))
        UpdateVisibility();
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
    for (auto* icon : findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
        auto const id = icon->property(TrayIdProperty).toString();
        if (icon != m_store && !m_own.contains(id))
            icon->setFixedSize(TrayCell());
    }
    m_arrow->SetSize();
}

QStringList TrayWidget::Programs() const
{
    QStringList programs;
    for (auto const& entry : InOrder())
        programs << entry.id + QLatin1Char('\n') + entry.icon->toolTip().section(QLatin1Char('\n'), 0, 0);
    return programs;
}

void TrayWidget::UpdateVisibility()
{
    if (m_drag)
        return; // it ends with this
    m_ownThere = OwnThere();
    auto const settings = Settings();
    auto const entries = InOrder();
    auto* box = m_arrow->Popup() && m_arrow->Popup()->isVisible() ? m_arrow->Popup() : nullptr;
    bool hasHidden = false;
    QList<QWidget*> first; // those that are only here for a notification
    QList<QWidget*> others;
    QSet<QWidget*> shown;
    for (auto const& entry : entries) {
        bool isHidden = IsHidden(settings, entry);
        hasHidden = hasHidden || isHidden;
        if (m_isExpanded)
            isHidden = false;
        bool const isWanted = m_shownFor.values().contains(entry.id);
        if (isHidden && !isWanted)
            continue;
        (isHidden ? first : others) << entry.icon;
        shown << entry.icon;
    }
    for (auto it = m_icons.begin(); it != m_icons.end(); ++it)
        it.value()->setVisible(shown.contains(it.value()));
    // Those of the system that nobody sees wait elsewhere, as they are shown or not for
    // reasons of their own.
    for (auto* widget : std::as_const(m_own)) {
        bool const isHere = widget->parentWidget() == this;
        if (shown.contains(widget) == isHere || widget->isHidden())
            continue;
        if (isHere) {
            m_layout->removeWidget(widget);
            m_arranged.removeAll(widget);
            TakeHome(*widget);
        }
    }
    auto const all = first + others;
    if (all != m_arranged) {
        for (auto* icon : all) {
            m_layout->removeWidget(icon);
            if (icon->property(InBoxProperty).toBool())
                TakeHome(*icon);
            bool const isGone = icon->isHidden();
            m_layout->addWidget(icon);
            icon->setVisible(!isGone);
        }
        m_arranged = all;
    }
    m_arrow->setVisible(hasHidden);
    if (!hasHidden)
        m_isExpanded = false;
    if (std::exchange(m_hasHidden, hasHidden) != hasHidden) {
        Q_EMIT ArrowChanged();
        // As the original, but only the first time
        if (hasHidden && HidesInPlace() && !settings.GetBool("Taskbar", "ToldOfHiding").value_or(false)) {
            auto changed = Settings();
            changed.Set("Taskbar", "ToldOfHiding", "true");
            changed.Save(XdgPaths::SettingsFile());
            QTimer::singleShot(500, m_arrow, [this] { ShowBalloon(*m_arrow, QString(), tr("Hiding your inactive notification icons..."), tr("To see the hidden icons, click this button.")); });
        }
    }
    if (box)
        box->Refresh();
    // An empty widget would still get the layout's spacing.
    setVisible(!m_lent.isEmpty() || !entries.isEmpty());
}

}

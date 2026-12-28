// SPDX-License-Identifier: BSD-2-Clause
#include "NotificationStack.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>

#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QScreen>
#include <QWindow>

namespace Vitre {

static constexpr int s_right = 3;   // to the edge of the screen
static constexpr int s_bottom = 1; // to the taskbar
static constexpr int s_corner = 16; // from the tail to the nearest edge of the balloon
static constexpr int s_gap = 3;
static constexpr int s_shadow = 16; // room for it
// In Windows XP, the tail goes on over the taskbar, up to an icon.
// In Windows 7, it reaches the middle of the icon.
static int OverTaskbar()
{
    if (NotificationView::IsSeven())
        return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Taskbar", "SmallIcons").value_or(false) ? 16 : 21;
    return NotificationView::IsVista() ? 13 : 14;
}
static constexpr int s_farthest = 700; // of an icon, from the right edge

static std::string TaskbarEdge() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get("Taskbar", "Edge").value_or("Bottom"); }

class NotificationStack::Surface final : public QWidget {
public:
    Surface()
    {
        setWindowTitle(QStringLiteral("Notifications"));
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        if (settings.GetBool("Appearance", "WindowShadows").value_or(settings.GetBool("Appearance", "Shadows").value_or(false))) {
            if (auto const path = XdgPaths::FindResource("Shadows/Light.png"))
                m_shadow = QImage(QString::fromStdString(path->string()));
        }
    }

    QList<NotificationView*> views;
    std::function<void()> resized;

    // Where the vertical side of the tail is, and on which side of the tail
    int tip { 0 };
    bool isLeft { false };
    bool hasTail { true }; // only above a taskbar
    int TailLeft() const { return isLeft ? tip : tip - NotificationView::TailWidth() + 1; }

protected:
    void resizeEvent(QResizeEvent*) override { resized(); }

    // See ShadowImages in WindowServer for what is where in the picture.
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (NotificationView::IsSeven()) {
            PaintLikeSeven(painter);
            return;
        }
        if (NotificationView::IsVista())
            ; // which have none
        else if (NotificationView::IsXp())
            DrawSoftShadows(painter);
        else if (!m_shadow.isNull())
            DrawShadows(painter);
        if (views.isEmpty() || !hasTail)
            return;
        auto const area = views.first()->geometry();
        int const tail = NotificationView::TailWidth();
        int const left = TailLeft();
        if (NotificationView::IsVista()) {
            QtCanvas canvas(painter);
            painter.setOpacity(views.first()->Opacity());
            // The balloon itself has the line that both share, or it would be seen
            // twice while they fade.
            painter.setClipRect(0, area.bottom() + 1, width(), height());
            ThemeWatcher::Instance().Current().GetSkin()->Draw(canvas, { left, area.bottom(), tail, tail }, "tooltip.balloonstem", isLeft ? 5 : 3);
            return;
        }
        // Straight down at one side, and slanted at the other
        painter.setOpacity(views.first()->Opacity());
        for (int i = 0; i < tail; ++i) {
            int const y = area.bottom() + 1 + i;
            int const from = isLeft ? left : left + i;
            painter.fillRect(from, y, tail - i, 1, NotificationView::FillColor());
            painter.fillRect(from, y, 1, 1, NotificationView::BorderColor());
            painter.fillRect(from + tail - i - 1, y, 1, 1, NotificationView::BorderColor());
        }
    }

private:
    // The tail and the shadows. The balloons themselves are painted by their views.
    void PaintLikeSeven(QPainter& painter) const
    {
        // How dark each pixel is that lies so far to the right and below, as measured
        static constexpr double strengths[] = { 0.188, 0.179, 0.134, 0.03 };
        for (auto const* view : views) {
            bool const isFirst = hasTail && view == views.first();
            auto const shape = NotificationView::SevenShape(view->geometry(), isFirst ? tip : -1, isLeft);
            painter.setOpacity(view->Opacity());
            painter.setClipRegion(QRegion(rect()) - shape);
            for (int i = 0; i < int(std::size(strengths)); ++i) {
                for (auto const& part : shape.translated(i + 1, i + 1))
                    painter.fillRect(part, QColor(0, 0, 0, qRound(255 * strengths[i])));
            }
            if (isFirst) {
                painter.setClipRect(0, view->geometry().bottom() + 1, width(), height());
                NotificationView::PaintSeven(painter, shape);
            }
        }
    }

    // To the right and below, as Windows XP has it for everything that is on top
    void DrawSoftShadows(QPainter& painter) const
    {
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 24));
        for (auto const* view : views) {
            painter.setOpacity(view->Opacity());
            QPainterPath path;
            path.addRoundedRect(view->geometry(), 7, 7);
            if (hasTail && view == views.first()) {
                int const tail = NotificationView::TailWidth();
                int const x = TailLeft();
                int const y = view->geometry().bottom() - 1;
                double const end = isLeft ? x : x + tail;
                path.addPolygon(QPolygonF({ QPointF(x - (isLeft ? 0 : 1), y), QPointF(x + tail + (isLeft ? 1 : 0), y), QPointF(end, y + tail), QPointF(x - (isLeft ? 0 : 1), y) }));
            }
            path.setFillRule(Qt::WindingFill);
            for (int i = 1; i <= 5; ++i)
                painter.drawPath(path.translated(i, i));
        }
        painter.restore();
    }

    void DrawShadows(QPainter& painter) const
    {
        int const c = m_shadow.height() / 2;
        auto const cell = [&](int column, int row, int width = 1) { return QRect(column * c, row * c, width * c, c); };
        for (auto const* view : views) {
            auto const r = view->geometry();
            for (int row = 0; row < 2; ++row) {
                int const y = row == 0 ? r.top() - c : r.bottom() + 1;
                painter.drawImage(QPoint(r.left() - c, y), m_shadow, cell(0, row, 2));
                painter.drawImage(QRect(r.left() + c, y, r.width() - 2 * c, c), m_shadow, cell(2, row));
                painter.drawImage(QPoint(r.right() + 1 - c, y), m_shadow, cell(3, row, 2));
                int const x = row == 0 ? r.left() - c : r.right() + 1;
                painter.drawImage(QPoint(x, r.top()), m_shadow, cell(5, row));
                painter.drawImage(QRect(x, r.top() + c, c, r.height() - 2 * c), m_shadow, cell(6, row));
                painter.drawImage(QPoint(x, r.bottom() + 1 - c), m_shadow, cell(7, row));
            }
        }
    }

    QImage m_shadow;
};

NotificationStack::NotificationStack()
{
    connect(&MainScreen::Instance(), &MainScreen::Changed, this, [this] {
        // To the new main screen, or back after another console was in use.
        delete m_surface;
        Open();
    });
}

NotificationStack::~NotificationStack() { delete m_surface; }

int NotificationStack::Find(uint id) const
{
    for (int i = 0; i < m_notifications.size(); ++i) {
        if (m_notifications[i].id == id)
            return i;
    }
    return -1;
}

Notification const* NotificationStack::Get(uint id) const
{
    int const index = Find(id);
    return index < 0 ? nullptr : &m_notifications[index];
}

void NotificationStack::Open()
{
    auto* screen = MainScreen::Instance().Get();
    if (m_surface || m_notifications.isEmpty() || !screen)
        return;
    m_surface = new Surface;
    m_surface->resized = [this] { Arrange(); };
    m_surface->resize(NotificationView::MostWidth() + s_right + s_shadow + s_farthest, screen->size().height());
    for (auto const& notification : m_notifications)
        Show(Notification(notification));
    LayerOptions options;
    options.screen = screen;
    options.layer = LayerOptions::Layer::Overlay;
    options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::RightEdge;
    options.name = QStringLiteral("notifications");
    options.closed = [this] {
        QMetaObject::invokeMethod(this, [this] {
            delete m_surface;
            Open(); }, Qt::QueuedConnection);
    };
    if (!MakeLayerSurface(*m_surface, options)) {
        Log(LogLevel::Error, "Notifications", "this must run in a Wayland session with layer-shell support");
        delete m_surface;
        m_notifications.clear();
        return;
    }
    Arrange();
    m_surface->show();
    if (NotificationView::IsXp() && TaskbarEdge() == "Bottom")
        UpdateLayerSurface(*m_surface, LayerOptions::Layer::Overlay, 0, -OverTaskbar());
}

void NotificationStack::Show(Notification const& notification)
{
    int const index = Find(notification.id);
    if (index < 0)
        m_notifications.append(notification);
    else
        m_notifications[index] = notification;
    if (!m_surface) {
        Open();
        return;
    }
    for (auto* view : m_surface->views) {
        if (view->Content().id == notification.id && !view->IsLeaving()) {
            view->SetContent(notification);
            return;
        }
    }
    auto* view = new NotificationView(notification, m_surface);
    uint const id = notification.id;
    connect(view, &NotificationView::Resized, this, &NotificationStack::Arrange);
    connect(view, &NotificationView::Faded, m_surface, qOverload<>(&QWidget::update));
    connect(view, &NotificationView::Expired, this, [this, id] { Q_EMIT Expired(id); }, Qt::QueuedConnection);
    connect(view, &NotificationView::Dismissed, this, [this, id] { Q_EMIT Dismissed(id); }, Qt::QueuedConnection);
    connect(view, &NotificationView::Customize, this, [this, id] {
        QProcess::startDetached(QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), { QStringLiteral("control:/NotificationAreaIcons") });
        Q_EMIT Dismissed(id);
    }, Qt::QueuedConnection);
    connect(view, &NotificationView::Invoked, this, [this, id](QString const& action) { Q_EMIT Invoked(id, action); }, Qt::QueuedConnection);
    m_surface->views.append(view);
    view->show();
    Arrange();
}

void NotificationStack::Remove(uint id)
{
    int const index = Find(id);
    if (index < 0)
        return;
    m_notifications.removeAt(index);
    if (!m_surface)
        return;
    if (NotificationView::FadesOut()) {
        for (auto* view : QList(m_surface->views)) {
            if (view->Content().id != id || view->IsLeaving())
                continue;
            connect(view, &NotificationView::Left, this, [this, view] { TakeAway(view); }, Qt::QueuedConnection);
            view->Leave();
        }
        return;
    }
    if (m_notifications.isEmpty()) {
        delete m_surface;
        return;
    }
    for (auto* view : QList(m_surface->views)) {
        if (view->Content().id == id)
            TakeAway(view);
    }
}

void NotificationStack::TakeAway(NotificationView* view)
{
    // Another surface may have taken the place of the one that it was on.
    if (!m_surface || !m_surface->views.removeOne(view))
        return;
    if (m_surface->views.isEmpty() && m_notifications.isEmpty()) {
        m_surface->deleteLater();
        m_surface = nullptr;
        return;
    }
    view->hide();
    view->deleteLater();
    Arrange();
}

void NotificationStack::Arrange()
{
    if (!m_surface)
        return;
    // The first one is at the bottom, next to the tray.
    int const tail = NotificationView::TailWidth();
    auto const edge = TaskbarEdge();
    m_surface->hasTail = edge == "Bottom";
    int bottom = m_surface->height() - (!m_surface->hasTail ? s_gap : NotificationView::IsSeven() ? NotificationView::SevenTail : NotificationView::IsVista() ? tail - 1 : s_bottom + tail);
    int top = s_gap;
    QRegion input;
    // It begins at the icon that it is about if there is room for it, and else ends
    // there, as in Windows.
    int right = s_right;
    int const end = m_surface->width();
    m_surface->isLeft = false;
    m_surface->tip = end - s_right - 1 - NotificationView::TailRight;
    if (auto const* first = m_surface->views.isEmpty() ? nullptr : m_surface->views.first(); first && first->Content().anchor >= 0 && m_surface->hasTail) {
        int const tip = end - std::clamp(first->Content().anchor, 4, s_farthest);
        m_surface->tip = tip;
        m_surface->isLeft = tip - s_corner + first->width() <= end;
        right = m_surface->isLeft ? end - (tip - s_corner + first->width()) : std::max(0, end - 1 - tip - s_corner);
    }
    for (auto* view : m_surface->views) {
        // Always next to the tray
        view->move(end - right - view->width(), edge == "Top" ? top : bottom - view->height());
        top += view->height() + s_gap;
        view->SetTail(m_surface->hasTail && view == m_surface->views.first() ? (NotificationView::IsSeven() ? m_surface->tip : m_surface->TailLeft()) - view->x() : -1);
        bottom -= view->height() + s_gap;
        input += view->geometry();
    }
    // The rest of the surface lets the mouse through.
    // Not QWidget::setMask(), which would also keep the shadows from being cleared.
    if (auto* window = m_surface->windowHandle())
        window->setMask(input);
    m_surface->update();
}

}

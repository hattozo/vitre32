// SPDX-License-Identifier: BSD-2-Clause
#include "NotificationStack.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>

#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QWindow>

namespace Vitre {

static constexpr int s_right = 3;   // to the edge of the screen
static constexpr int s_bottom = 1; // to the taskbar
static constexpr int s_tail = NotificationView::TailWidth; // it is as high
static constexpr int s_gap = 3;
static constexpr int s_shadow = 16; // room for it
// In Windows XP, the tail goes on over the taskbar, up to an icon.
static constexpr int s_overTaskbar = 14;
static constexpr int s_farthest = 700; // of an icon, from the right edge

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

    // Where the tail ends
    int Tip() const
    {
        auto const area = views.first()->geometry();
        int const anchor = views.first()->Content().anchor;
        if (!NotificationView::IsXp() || anchor < 0)
            return area.right() - NotificationView::TailRight;
        return std::clamp(width() - anchor, area.left() + 2 * s_tail, area.right() - 8);
    }

protected:
    void resizeEvent(QResizeEvent*) override { resized(); }

    // See ShadowImages in WindowServer for what is where in the picture.
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (NotificationView::IsXp())
            DrawSoftShadows(painter);
        else if (!m_shadow.isNull())
            DrawShadows(painter);
        if (views.isEmpty())
            return;
        // Straight down at the right, and slanted at the left
        auto const& theme = ThemeWatcher::Instance().Current();
        auto const area = views.first()->geometry();
        int const x = Tip();
        for (int i = 0; i < s_tail; ++i) {
            painter.fillRect(x - s_tail + 1 + i, area.bottom() + 1 + i, s_tail - i, 1, ToQColor(theme[ColorRole::InfoWindow]));
            painter.fillRect(x - s_tail + 1 + i, area.bottom() + 1 + i, 1, 1, ToQColor(theme[ColorRole::WindowFrame]));
            painter.fillRect(x, area.bottom() + 1 + i, 1, 1, ToQColor(theme[ColorRole::WindowFrame]));
        }
    }

private:
    // To the right and below, as Windows XP has it for everything that is on top
    void DrawSoftShadows(QPainter& painter) const
    {
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 24));
        for (auto const* view : views) {
            QPainterPath path;
            path.addRoundedRect(view->geometry(), 7, 7);
            if (view == views.first()) {
                int const x = Tip();
                int const y = view->geometry().bottom() - 1;
                path.addPolygon(QPolygonF({ QPointF(x - s_tail, y), QPointF(x + 1, y), QPointF(x + 1, y + s_tail), QPointF(x - s_tail, y) }));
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
    m_surface->resize(NotificationView::MostWidth() + s_right + s_shadow + (NotificationView::IsXp() ? s_farthest : 0), screen->size().height());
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
    if (NotificationView::IsXp())
        UpdateLayerSurface(*m_surface, LayerOptions::Layer::Overlay, 0, -s_overTaskbar);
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
        if (view->Content().id == notification.id) {
            view->SetContent(notification);
            return;
        }
    }
    auto* view = new NotificationView(notification, m_surface);
    uint const id = notification.id;
    connect(view, &NotificationView::Resized, this, &NotificationStack::Arrange);
    connect(view, &NotificationView::Expired, this, [this, id] { Q_EMIT Expired(id); }, Qt::QueuedConnection);
    connect(view, &NotificationView::Dismissed, this, [this, id] { Q_EMIT Dismissed(id); }, Qt::QueuedConnection);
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
    if (m_notifications.isEmpty()) {
        delete m_surface;
        return;
    }
    for (auto* view : QList(m_surface->views)) {
        if (view->Content().id == id) {
            m_surface->views.removeOne(view);
            view->hide();
            view->deleteLater();
        }
    }
    Arrange();
}

void NotificationStack::Arrange()
{
    if (!m_surface)
        return;
    // The first one is at the bottom, next to the tray.
    int bottom = m_surface->height() - s_bottom - s_tail;
    QRegion input;
    // The icon is near its right side, if there is room.
    int right = s_right;
    if (NotificationView::IsXp() && !m_surface->views.isEmpty() && m_surface->views.first()->Content().anchor >= 0)
        right = std::clamp(m_surface->views.first()->Content().anchor - NotificationView::TailRight - 1, s_right, s_farthest);
    for (auto* view : m_surface->views) {
        view->SetTail(view == m_surface->views.first());
        view->move(m_surface->width() - right - view->width(), bottom - view->height());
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

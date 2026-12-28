// SPDX-License-Identifier: BSD-2-Clause
// This uses private Qt headers, and is the only file outside the platform
// theme that does. A Qt update may require changes here.
#include "LayerShell.h"

#include "Global.h"
#include "MainScreen.h"
#include "Protocols.h"

#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QWidget>
#include <QWindow>
#include <qpa/qwindowsysteminterface.h>
#include <qpa/qplatformnativeinterface.h>
#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

namespace Vitre {

using QtWaylandClient::QWaylandShellSurface;
using QtWaylandClient::QWaylandWindow;

namespace {

class LayerSurface final : public QWaylandShellSurface {
public:
    LayerSurface(zwlr_layer_shell_v1* shell, QWaylandWindow* window, LayerOptions const& options)
        : QWaylandShellSurface(window)
        , m_options(options)
    {
        // Qt may believe that the window is on another screen.
        auto* screen = options.screen ? options.screen->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
        m_surface = zwlr_layer_shell_v1_get_layer_surface(shell, wlSurface(), screen ? screen->output() : nullptr,
            std::uint32_t(options.layer), options.name.toUtf8().constData());
        static zwlr_layer_surface_v1_listener const listener = {
            .configure = [](void* data, zwlr_layer_surface_v1*, std::uint32_t serial, std::uint32_t width, std::uint32_t height) {
                static_cast<LayerSurface*>(data)->Configured(serial, QSize(int(width), int(height)));
            },
            .closed = [](void* data, zwlr_layer_surface_v1*) {
                if (auto const& closed = static_cast<LayerSurface*>(data)->m_options.closed)
                    closed();
            },
        };
        zwlr_layer_surface_v1_add_listener(m_surface, &listener, this);

        std::uint32_t anchors = 0;
        if (options.anchors & Qt::TopEdge)
            anchors |= ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
        if (options.anchors & Qt::BottomEdge)
            anchors |= ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
        if (options.anchors & Qt::LeftEdge)
            anchors |= ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
        if (options.anchors & Qt::RightEdge)
            anchors |= ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
        zwlr_layer_surface_v1_set_anchor(m_surface, anchors);
        auto const size = window->window()->size();
        // Zero means as large as possible.
        zwlr_layer_surface_v1_set_size(m_surface, Stretches(Qt::LeftEdge | Qt::RightEdge) ? 0 : std::uint32_t(size.width()),
            Stretches(Qt::TopEdge | Qt::BottomEdge) ? 0 : std::uint32_t(size.height()));
        zwlr_layer_surface_v1_set_exclusive_zone(m_surface, options.exclusiveZone);
        zwlr_layer_surface_v1_set_keyboard_interactivity(m_surface, std::uint32_t(options.keyboard));
        if (options.anchors == (Qt::TopEdge | Qt::LeftEdge))
            zwlr_layer_surface_v1_set_margin(m_surface, options.place.y(), 0, 0, options.place.x());
        // A screen can move without the surface getting another size, for example
        // when a second one comes up at the logon. The compositor says nothing then.
        if (auto* where = options.screen ? options.screen.data() : window->window()->screen()) {
            m_screenMoved = QObject::connect(where, &QScreen::geometryChanged, window->window(), [this] {
                if (m_configured && !m_size.isEmpty())
                    ReportPosition();
            });
        }
    }

    ~LayerSurface() override
    {
        QObject::disconnect(m_screenMoved);
        zwlr_layer_surface_v1_destroy(m_surface);
    }

    void Update(LayerOptions::Layer layer, int exclusiveZone, int margin)
    {
        if (zwlr_layer_surface_v1_get_version(m_surface) >= ZWLR_LAYER_SURFACE_V1_SET_LAYER_SINCE_VERSION)
            zwlr_layer_surface_v1_set_layer(m_surface, std::uint32_t(layer));
        zwlr_layer_surface_v1_set_exclusive_zone(m_surface, exclusiveZone);
        if (Stretches(Qt::TopEdge | Qt::BottomEdge) && !Stretches(Qt::LeftEdge | Qt::RightEdge) && m_isAtSide)
            zwlr_layer_surface_v1_set_margin(m_surface, 0, margin, 0, margin);
        else
            zwlr_layer_surface_v1_set_margin(m_surface, margin, 0, margin, 0);
        // The taskbar is lower in the classic schemes.
        auto const size = m_wanted.isEmpty() ? window()->window()->size() : m_wanted;
        zwlr_layer_surface_v1_set_size(m_surface, Stretches(Qt::LeftEdge | Qt::RightEdge) ? 0 : std::uint32_t(size.width()),
            Stretches(Qt::TopEdge | Qt::BottomEdge) ? 0 : std::uint32_t(size.height()));
        wl_surface_commit(wlSurface());
    }

    void Place(LayerOptions::Layer layer, QPoint place)
    {
        m_options.place = place;
        if (zwlr_layer_surface_v1_get_version(m_surface) >= ZWLR_LAYER_SURFACE_V1_SET_LAYER_SINCE_VERSION)
            zwlr_layer_surface_v1_set_layer(m_surface, std::uint32_t(layer));
        zwlr_layer_surface_v1_set_margin(m_surface, place.y(), 0, 0, place.x());
        auto const size = window()->window()->size();
        zwlr_layer_surface_v1_set_size(m_surface, std::uint32_t(size.width()), std::uint32_t(size.height()));
        wl_surface_commit(wlSurface());
        if (m_configured && !m_size.isEmpty())
            ReportPosition();
    }

    // With the next Update()
    void MoveTo(Qt::Edges anchors, QSize size)
    {
        m_options.anchors = anchors;
        m_wanted = size;
        m_isAtSide = true;
        std::uint32_t edges = 0;
        for (auto const& [edge, anchor] : { std::pair { Qt::TopEdge, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP }, { Qt::BottomEdge, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM },
                 { Qt::LeftEdge, ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT }, { Qt::RightEdge, ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT } })
            edges |= anchors & edge ? std::uint32_t(anchor) : 0;
        zwlr_layer_surface_v1_set_anchor(m_surface, edges);
    }

    bool isExposed() const override { return m_configured; }

    void applyConfigure() override
    {
        if (m_serial)
            zwlr_layer_surface_v1_ack_configure(m_surface, m_serial);
        m_serial = 0;
        ReportPosition();
    }

    // Tells Qt where the surface is, or it would place menus wrongly.
    void ReportPosition()
    {
        auto const screen = (m_options.screen ? m_options.screen.data() : window()->window()->screen())->geometry();
        QPoint position = screen.topLeft();
        if (!(m_options.anchors & Qt::LeftEdge) && (m_options.anchors & Qt::RightEdge))
            position.setX(screen.right() + 1 - m_size.width());
        if (!(m_options.anchors & Qt::TopEdge) && (m_options.anchors & Qt::BottomEdge))
            position.setY(screen.bottom() + 1 - m_size.height());
        if (m_options.anchors == (Qt::TopEdge | Qt::LeftEdge))
            position += m_options.place;
        setGeometryFromApplyConfigure(position, m_size);
        // Qt itself reports this only for windows that are already visible.
        QWindowSystemInterface::handleGeometryChange(window()->window(), QRect(position, m_size));
    }

    void attachPopup(QWaylandShellSurface* popup) override
    {
        auto const role = popup->surfaceRole();
        if (auto* const* handle = std::any_cast<::xdg_popup*>(&role))
            zwlr_layer_surface_v1_get_popup(m_surface, *handle);
    }

private:
    bool Stretches(Qt::Edges edges) const { return (m_options.anchors & edges) == edges; }

    void Configured(std::uint32_t serial, QSize size)
    {
        m_serial = serial;
        m_size = size;
        if (m_configured) {
            applyConfigureWhenPossible();
            return;
        }
        m_configured = true;
        applyConfigure();
        window()->updateExposure();
    }

    LayerOptions m_options;
    QSize m_wanted;            // after moving
    bool m_isAtSide { false }; // the margin is that of a panel, which can be at any edge
    QMetaObject::Connection m_screenMoved;
    zwlr_layer_surface_v1* m_surface;
    QSize m_size;
    std::uint32_t m_serial { 0 };
    bool m_configured { false };
};

class LayerIntegration final : public QtWaylandClient::QWaylandShellIntegration {
public:
    LayerIntegration(zwlr_layer_shell_v1* shell, LayerOptions options)
        : m_shell(shell)
        , m_options(std::move(options))
    {
    }
    bool initialize(QtWaylandClient::QWaylandDisplay*) override { return true; }
    QWaylandShellSurface* createShellSurface(QWaylandWindow* window) override { return new LayerSurface(m_shell, window, m_options); }

private:
    zwlr_layer_shell_v1* m_shell;
    LayerOptions m_options;
};

// A surface of the lock screen, which covers a whole screen.
class LockSurface final : public QWaylandShellSurface {
public:
    // Qt may believe that the window is on another screen.
    LockSurface(ext_session_lock_v1* lock, QScreen* screen, QWaylandWindow* window)
        : QWaylandShellSurface(window)
        , m_surface(ext_session_lock_v1_get_lock_surface(lock, wlSurface(), Output(screen)))
        , m_screen(screen)
    {
        static ext_session_lock_surface_v1_listener const listener = {
            .configure = [](void* data, ext_session_lock_surface_v1*, std::uint32_t serial, std::uint32_t width, std::uint32_t height) {
                auto* self = static_cast<LockSurface*>(data);
                self->m_serial = serial;
                self->m_size = QSize(int(width), int(height));
                if (self->m_configured) {
                    self->applyConfigureWhenPossible();
                    return;
                }
                self->m_configured = true;
                self->applyConfigure();
                self->window()->updateExposure(); },
        };
        ext_session_lock_surface_v1_add_listener(m_surface, &listener, this);
    }

    ~LockSurface() override { ext_session_lock_surface_v1_destroy(m_surface); }

    bool isExposed() const override { return m_configured; }
    // Committing before the first configure event is an error here.
    bool commitSurfaceRole() const override { return false; }

    void applyConfigure() override
    {
        if (m_serial)
            ext_session_lock_surface_v1_ack_configure(m_surface, m_serial);
        m_serial = 0;
        auto const position = m_screen ? m_screen->geometry().topLeft() : QPoint();
        setGeometryFromApplyConfigure(position, m_size);
        QWindowSystemInterface::handleGeometryChange(window()->window(), QRect(position, m_size));
    }

    static wl_output* Output(QScreen* screen)
    {
        auto* wayland = screen->nativeInterface<QNativeInterface::QWaylandScreen>();
        return wayland ? wayland->output() : nullptr;
    }

private:
    ext_session_lock_surface_v1* m_surface;
    QPointer<QScreen> m_screen;
    QSize m_size;
    std::uint32_t m_serial { 0 };
    bool m_configured { false };
};

class LockIntegration final : public QtWaylandClient::QWaylandShellIntegration {
public:
    LockIntegration(ext_session_lock_v1* lock, QScreen* screen)
        : m_lock(lock)
        , m_screen(screen)
    {
    }
    bool initialize(QtWaylandClient::QWaylandDisplay*) override { return true; }
    QWaylandShellSurface* createShellSurface(QWaylandWindow* window) override { return new LockSurface(m_lock, m_screen, window); }

private:
    ext_session_lock_v1* m_lock;
    QScreen* m_screen;
};

zwlr_layer_shell_v1* FindLayerShell()
{
    static auto* const shell = static_cast<zwlr_layer_shell_v1*>(BindGlobal(&zwlr_layer_shell_v1_interface, 4));
    return shell;
}

}

void UpdateLayerSurface(QWidget& widget, LayerOptions::Layer layer, int exclusiveZone, int margin)
{
    auto* window = widget.windowHandle() ? dynamic_cast<QWaylandWindow*>(widget.windowHandle()->handle()) : nullptr;
    if (auto* surface = window ? dynamic_cast<LayerSurface*>(window->shellSurface()) : nullptr)
        surface->Update(layer, exclusiveZone, margin);
}

void PlaceLayerSurface(QWidget& widget, LayerOptions::Layer layer, QPoint place)
{
    auto* window = widget.windowHandle() ? dynamic_cast<QWaylandWindow*>(widget.windowHandle()->handle()) : nullptr;
    if (auto* surface = window ? dynamic_cast<LayerSurface*>(window->shellSurface()) : nullptr)
        surface->Place(layer, place);
}

void MoveLayerSurface(QWidget& widget, Qt::Edges anchors, QSize size)
{
    auto* window = widget.windowHandle() ? dynamic_cast<QWaylandWindow*>(widget.windowHandle()->handle()) : nullptr;
    if (auto* surface = window ? dynamic_cast<LayerSurface*>(window->shellSurface()) : nullptr)
        surface->MoveTo(anchors, size);
}

bool MakeLayerSurface(QWidget& widget, LayerOptions const& options)
{
    auto* shell = FindLayerShell();
    if (!shell)
        return false;
    if (options.screen)
        widget.setScreen(options.screen);
    widget.setAttribute(Qt::WA_NativeWindow);
    widget.winId(); // creates the platform window, but not its surface role
    auto* window = dynamic_cast<QWaylandWindow*>(widget.windowHandle()->handle());
    if (!window)
        return false;
    // Otherwise Qt pretends that every window is at its screen's corner, and
    // would place a panel's menus relative to that.
    QWaylandWindow::fixedToplevelPositions = false;
    // Lives as long as the process; there are only a few.
    window->setShellIntegration(new LayerIntegration(shell, options));
    return true;
}

bool MakeLockSurface(QWidget& widget, ext_session_lock_v1* lock, QScreen& screen)
{
    if (!LockSurface::Output(&screen))
        return false;
    widget.setAttribute(Qt::WA_NativeWindow);
    widget.winId();
    auto* window = dynamic_cast<QWaylandWindow*>(widget.windowHandle()->handle());
    if (!window)
        return false;
    window->setShellIntegration(new LockIntegration(lock, &screen));
    return true;
}

void SetShadowMargins(QWidget& widget, QMargins const& margins)
{
    // Otherwise, everything in the parent would get a window of its own, too, which
    // is never translucent.
    QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    widget.winId();
    if (auto* window = widget.windowHandle() ? dynamic_cast<QWaylandWindow*>(widget.windowHandle()->handle()) : nullptr)
        window->setCustomMargins(margins);
}

wl_proxy* WaylandToplevel(QWidget const& window)
{
    auto* handle = window.windowHandle();
    auto* native = QGuiApplication::platformNativeInterface();
    return handle && native ? static_cast<wl_proxy*>(native->nativeResourceForWindow("xdg_toplevel", handle)) : nullptr;
}

wl_surface* WaylandSurface(QWidget const& widget)
{
    auto* window = widget.windowHandle();
    auto* wayland = window ? dynamic_cast<QWaylandWindow*>(window->handle()) : nullptr;
    return wayland ? wayland->wlSurface() : nullptr;
}

LayerKeeper::LayerKeeper(On on, Create create)
    : m_on(on)
    , m_create(std::move(create))
{
    QObject::connect(&MainScreen::Instance(), &MainScreen::Changed, qGuiApp, [this] { Update(); });
    Update();
}

LayerKeeper::~LayerKeeper()
{
    for (auto const& [screen, widget] : m_widgets)
        delete widget;
}

void LayerKeeper::Closed(QScreen* screen)
{
    // Not from inside the event that reports it.
    QMetaObject::invokeMethod(qGuiApp, [this, screen] {
        if (auto const it = m_widgets.find(screen); it != m_widgets.end()) {
            delete it->second;
            m_widgets.erase(it);
        }
        Update(); }, Qt::QueuedConnection);
}

void LayerKeeper::Update()
{
    auto* main = MainScreen::Instance().Get();
    QList<QScreen*> wanted;
    if (m_on == On::MainScreen) {
        if (main)
            wanted << main;
    } else {
        for (auto* screen : QGuiApplication::screens()) {
            if (screen != main && MainScreen::IsReal(screen))
                wanted << screen;
        }
    }
    for (auto it = m_widgets.begin(); it != m_widgets.end();) {
        if (wanted.contains(it->first)) {
            ++it;
            continue;
        }
        delete it->second;
        it = m_widgets.erase(it);
    }
    for (auto* screen : wanted) {
        if (m_widgets.contains(screen))
            continue;
        auto* widget = m_create(*screen, [this, screen] { Closed(screen); });
        if (!widget) {
            QMetaObject::invokeMethod(qGuiApp, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
            return;
        }
        m_widgets.emplace(screen, widget);
    }
}

}

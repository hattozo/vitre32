// SPDX-License-Identifier: BSD-2-Clause
// This uses private Qt headers, and is the only file outside the platform
// theme that does. A Qt update may require changes here.
#include "LayerShell.h"

#include "Protocols.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWidget>
#include <QWindow>
#include <qpa/qwindowsysteminterface.h>
#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <cstring>

namespace Serene {

using QtWaylandClient::QWaylandShellSurface;
using QtWaylandClient::QWaylandWindow;

namespace {

class LayerSurface final : public QWaylandShellSurface {
public:
    LayerSurface(zwlr_layer_shell_v1* shell, QWaylandWindow* window, LayerOptions const& options)
        : QWaylandShellSurface(window)
        , m_options(options)
    {
        auto* screen = window->waylandScreen();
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
    }

    ~LayerSurface() override { zwlr_layer_surface_v1_destroy(m_surface); }

    bool isExposed() const override { return m_configured; }

    void applyConfigure() override
    {
        if (m_serial)
            zwlr_layer_surface_v1_ack_configure(m_surface, m_serial);
        m_serial = 0;
        // Tell Qt where the surface is, or it would place menus wrongly.
        auto const screen = window()->window()->screen()->geometry();
        QPoint position = screen.topLeft();
        if (!(m_options.anchors & Qt::LeftEdge) && (m_options.anchors & Qt::RightEdge))
            position.setX(screen.right() + 1 - m_size.width());
        if (!(m_options.anchors & Qt::TopEdge) && (m_options.anchors & Qt::BottomEdge))
            position.setY(screen.bottom() + 1 - m_size.height());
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

zwlr_layer_shell_v1* FindLayerShell()
{
    static auto* const shell = [] {
        zwlr_layer_shell_v1* found = nullptr;
        auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        if (!wayland)
            return found;
        // A queue of its own, to not run other listeners from here.
        auto* display = wayland->display();
        auto* queue = wl_display_create_queue(display);
        auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue);
        auto* registry = wl_display_get_registry(wrapper);
        wl_proxy_wrapper_destroy(wrapper);
        static wl_registry_listener const listener = {
            .global = [](void* data, wl_registry* r, std::uint32_t name, char const* interface, std::uint32_t version) {
                if (std::strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0)
                    *static_cast<zwlr_layer_shell_v1**>(data) = static_cast<zwlr_layer_shell_v1*>(
                        wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, std::min(version, 4u)));
            },
            .global_remove = [](void*, wl_registry*, std::uint32_t) {},
        };
        wl_registry_add_listener(registry, &listener, &found);
        wl_display_roundtrip_queue(display, queue);
        wl_registry_destroy(registry);
        // Its surfaces' events must arrive on Qt's queue.
        if (found)
            wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(found), nullptr);
        wl_event_queue_destroy(queue);
        return found;
    }();
    return shell;
}

}

bool MakeLayerSurface(QWidget& widget, LayerOptions const& options)
{
    auto* shell = FindLayerShell();
    if (!shell)
        return false;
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

LayerKeeper::LayerKeeper(std::function<QWidget*(std::function<void()>)> create)
    : m_create(std::move(create))
{
    // When a screen is added, Qt's placeholder may still be the primary one, so
    // this waits until that has been sorted out.
    auto const check = [this] { CreateIfPossible(); };
    QObject::connect(qGuiApp, &QGuiApplication::screenAdded, qGuiApp, check, Qt::QueuedConnection);
    QObject::connect(qGuiApp, &QGuiApplication::primaryScreenChanged, qGuiApp, check, Qt::QueuedConnection);
    CreateIfPossible();
}

LayerKeeper::~LayerKeeper() { delete m_widget; }

void LayerKeeper::Closed()
{
    if (m_pending)
        return;
    m_pending = true;
    // Not from inside the event that reports it.
    QMetaObject::invokeMethod(qGuiApp, [this] {
        m_pending = false;
        delete m_widget;
        m_widget = nullptr;
        CreateIfPossible(); }, Qt::QueuedConnection);
}

void LayerKeeper::CreateIfPossible()
{
    // Without any screen Qt has a placeholder, which has no wl_output.
    auto const* screen = QGuiApplication::primaryScreen();
    auto const* wayland = screen ? screen->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
    if (m_widget || m_pending || !wayland || !wayland->output())
        return;
    m_widget = m_create([this] { Closed(); });
    if (!m_widget)
        QMetaObject::invokeMethod(qGuiApp, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
}

}

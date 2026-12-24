// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorClient.h"

#include "Global.h"
#include "ShellListener.h"

#include <QGuiApplication>

#include <utility>

namespace Serene {

MonitorClient::MonitorClient(QObject* parent)
    : QObject(parent)
{
    m_shell = static_cast<serene_shell_v1*>(BindGlobal(&serene_shell_v1_interface, 3, [this](void* object) {
        auto* shell = static_cast<serene_shell_v1*>(object);
        static auto const listener = [] {
            auto l = EmptyShellListener();
            l.main_output = [](void* data, serene_shell_v1*, char const* name) { static_cast<MonitorClient*>(data)->m_layout.main = QString::fromUtf8(name); };
            l.monitor = [](void* data, serene_shell_v1*, char const* name, char const* description, std::int32_t width, std::int32_t height) {
                static_cast<MonitorClient*>(data)->m_incoming.append({ QString::fromUtf8(name), QString::fromUtf8(description), QSize(width, height), {}, {}, 1, {} });
            };
            l.monitor_mode = [](void* data, serene_shell_v1*, std::int32_t width, std::int32_t height, std::int32_t refresh) {
                if (auto& list = static_cast<MonitorClient*>(data)->m_incoming; !list.isEmpty())
                    list.last().modes.append({ QSize(width, height), refresh });
            };
            l.monitor_state = [](void* data, serene_shell_v1*, std::int32_t width, std::int32_t height, std::int32_t refresh, wl_fixed_t scale, std::int32_t x, std::int32_t y) {
                auto& list = static_cast<MonitorClient*>(data)->m_incoming;
                if (list.isEmpty())
                    return;
                list.last().mode = { QSize(width, height), refresh };
                list.last().scale = wl_fixed_to_double(scale);
                list.last().position = QPoint(x, y);
            };
            l.monitors_done = [](void* data, serene_shell_v1*) {
                auto* self = static_cast<MonitorClient*>(data);
                self->m_layout.monitors = std::exchange(self->m_incoming, {});
                Q_EMIT self->Changed();
            };
            l.monitors_applied = [](void* data, serene_shell_v1*, std::uint32_t success) { static_cast<MonitorClient*>(data)->m_applied = int(success); };
            return l;
        }();
        serene_shell_v1_add_listener(shell, &listener, this);
        if (serene_shell_v1_get_version(shell) >= SERENE_SHELL_V1_WATCH_MONITORS_SINCE_VERSION)
            serene_shell_v1_watch_monitors(shell);
    }));
    if (m_shell && serene_shell_v1_get_version(m_shell) < SERENE_SHELL_V1_WATCH_MONITORS_SINCE_VERSION) {
        serene_shell_v1_destroy(m_shell);
        m_shell = nullptr;
    }
}

MonitorClient::~MonitorClient()
{
    if (m_shell)
        serene_shell_v1_destroy(m_shell);
}

bool MonitorClient::Apply(MonitorLayout const& layout)
{
    if (!m_shell)
        return false;
    for (auto const& monitor : layout.monitors) {
        serene_shell_v1_set_monitor(m_shell, monitor.name.toUtf8().constData(), monitor.mode.size.width(), monitor.mode.size.height(), monitor.mode.refresh,
            wl_fixed_from_double(monitor.scale), monitor.position.x(), monitor.position.y());
    }
    m_applied = -1;
    serene_shell_v1_apply_monitors(m_shell, layout.main.toUtf8().constData());
    auto* display = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display();
    while (m_applied < 0 && wl_display_roundtrip(display) >= 0) { }
    return m_applied > 0;
}

void ReloadCompositorSettings()
{
    auto* shell = static_cast<serene_shell_v1*>(BindGlobal(&serene_shell_v1_interface, 1, [](void* object) {
        static auto const listener = EmptyShellListener();
        serene_shell_v1_add_listener(static_cast<serene_shell_v1*>(object), &listener, nullptr);
    }));
    if (!shell)
        return;
    serene_shell_v1_reload_theme(shell);
    serene_shell_v1_destroy(shell);
    wl_display_flush(qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display());
}

QString ActiveScreen()
{
    QString name;
    auto* shell = static_cast<serene_shell_v1*>(BindGlobal(&serene_shell_v1_interface, 4, [&](void* object) {
        static auto const listener = [] {
            auto l = EmptyShellListener();
            l.active_output = [](void* data, serene_shell_v1*, char const* output) { *static_cast<QString*>(data) = QString::fromUtf8(output); };
            return l;
        }();
        serene_shell_v1_add_listener(static_cast<serene_shell_v1*>(object), &listener, &name);
        if (serene_shell_v1_get_version(static_cast<serene_shell_v1*>(object)) >= SERENE_SHELL_V1_GET_ACTIVE_OUTPUT_SINCE_VERSION)
            serene_shell_v1_get_active_output(static_cast<serene_shell_v1*>(object));
    }));
    // The answer came before this returned, and nothing else may arrive.
    if (shell)
        serene_shell_v1_destroy(shell);
    return name;
}

}

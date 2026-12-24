// SPDX-License-Identifier: BSD-2-Clause
#include "ShellClient.h"

#include "Protocols.h"

#include <QGuiApplication>

#include <algorithm>
#include <string_view>

namespace Serene {

static QNativeInterface::QWaylandApplication* Wayland()
{
    return qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
}

static void Flush()
{
    if (auto* wayland = Wayland())
        wl_display_flush(wayland->display());
}

ShellWindow::ShellWindow(ShellClient& client, zwlr_foreign_toplevel_handle_v1* handle)
    : QObject(&client)
    , m_client(client)
    , m_handle(handle)
{
    static zwlr_foreign_toplevel_handle_v1_listener const listener = {
        .title = [](void* data, zwlr_foreign_toplevel_handle_v1*, char const* title) { static_cast<ShellWindow*>(data)->m_title = QString::fromUtf8(title); },
        .app_id = [](void* data, zwlr_foreign_toplevel_handle_v1*, char const* id) { static_cast<ShellWindow*>(data)->m_appId = QString::fromUtf8(id); },
        .output_enter = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
        .output_leave = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
        .state = [](void* data, zwlr_foreign_toplevel_handle_v1*, wl_array* array) {
            auto* self = static_cast<ShellWindow*>(data);
            auto const* first = static_cast<std::uint32_t const*>(array->data);
            auto const* last = first + array->size / sizeof(std::uint32_t);
            auto const has = [&](std::uint32_t state) { return std::find(first, last, state) != last; };
            self->m_active = has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED);
            self->m_minimized = has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED);
            self->m_maximized = has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED);
        },
        .done = [](void* data, zwlr_foreign_toplevel_handle_v1*) {
            auto* self = static_cast<ShellWindow*>(data);
            if (!self->m_announced) {
                self->m_announced = true;
                self->m_client.m_windows.append(self);
                Q_EMIT self->m_client.WindowAdded(self);
            }
            Q_EMIT self->Changed();
        },
        .closed = [](void* data, zwlr_foreign_toplevel_handle_v1*) {
            auto* self = static_cast<ShellWindow*>(data);
            if (self->m_client.m_windows.removeOne(self))
                Q_EMIT self->m_client.WindowRemoved(self);
            self->deleteLater();
        },
        .parent = [](void*, zwlr_foreign_toplevel_handle_v1*, zwlr_foreign_toplevel_handle_v1*) {},
    };
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &listener, this);
}

ShellWindow::~ShellWindow() { zwlr_foreign_toplevel_handle_v1_destroy(m_handle); }

void ShellWindow::Activate()
{
    if (auto* wayland = Wayland(); wayland && wayland->seat())
        zwlr_foreign_toplevel_handle_v1_activate(m_handle, wayland->seat());
    Flush();
}

void ShellWindow::SetMinimized(bool minimized)
{
    minimized ? zwlr_foreign_toplevel_handle_v1_set_minimized(m_handle) : zwlr_foreign_toplevel_handle_v1_unset_minimized(m_handle);
    Flush();
}

void ShellWindow::SetMaximized(bool maximized)
{
    maximized ? zwlr_foreign_toplevel_handle_v1_set_maximized(m_handle) : zwlr_foreign_toplevel_handle_v1_unset_maximized(m_handle);
    Flush();
}

void ShellWindow::Close()
{
    zwlr_foreign_toplevel_handle_v1_close(m_handle);
    Flush();
}

void ShellWindow::MoveToWorkspace(int workspace)
{
    if (m_client.m_shell)
        serene_shell_v1_set_toplevel_workspace(m_client.m_shell, m_handle, std::uint32_t(workspace));
    Flush();
}

ShellClient::ShellClient(QObject* parent)
    : QObject(parent)
{
    auto* wayland = Wayland();
    if (!wayland)
        return;
    // Everything stays on the queue that Qt itself handles in its event loop.
    m_registry = wl_display_get_registry(wayland->display());
    static wl_registry_listener const listener = {
        .global = [](void* data, wl_registry* registry, std::uint32_t name, char const* type, std::uint32_t version) {
            auto* self = static_cast<ShellClient*>(data);
            std::string_view const interface(type);
            if (interface == serene_shell_v1_interface.name) {
                self->m_shell = static_cast<serene_shell_v1*>(wl_registry_bind(registry, name, &serene_shell_v1_interface, 1));
                static serene_shell_v1_listener const shellListener = {
                    .workspace_count = [](void* d, serene_shell_v1*, std::uint32_t count) {
                        static_cast<ShellClient*>(d)->m_workspaceCount = int(count);
                        Q_EMIT static_cast<ShellClient*>(d)->WorkspacesChanged();
                    },
                    .current_workspace = [](void* d, serene_shell_v1*, std::uint32_t index) {
                        static_cast<ShellClient*>(d)->m_workspace = int(index);
                        Q_EMIT static_cast<ShellClient*>(d)->WorkspacesChanged();
                    },
                    // The Qt plugins notice by themselves.
                    .theme_changed = [](void*, serene_shell_v1*) {},
                    .system_menu_requested = [](void* d, serene_shell_v1*) { Q_EMIT static_cast<ShellClient*>(d)->SystemMenuRequested(); },
                };
                serene_shell_v1_add_listener(self->m_shell, &shellListener, self);
            } else if (interface == zwlr_foreign_toplevel_manager_v1_interface.name) {
                self->m_manager = static_cast<zwlr_foreign_toplevel_manager_v1*>(
                    wl_registry_bind(registry, name, &zwlr_foreign_toplevel_manager_v1_interface, std::min(version, 3u)));
                static zwlr_foreign_toplevel_manager_v1_listener const managerListener = {
                    .toplevel = [](void* d, zwlr_foreign_toplevel_manager_v1*, zwlr_foreign_toplevel_handle_v1* handle) {
                        static_cast<ShellClient*>(d)->AddWindow(handle);
                    },
                    .finished = [](void*, zwlr_foreign_toplevel_manager_v1*) {},
                };
                zwlr_foreign_toplevel_manager_v1_add_listener(self->m_manager, &managerListener, self);
            }
        },
        .global_remove = [](void*, wl_registry*, std::uint32_t) {},
    };
    wl_registry_add_listener(m_registry, &listener, this);
    wl_display_roundtrip(wayland->display());
}

ShellClient::~ShellClient()
{
    // While the connection still exists.
    for (auto* window : findChildren<ShellWindow*>(Qt::FindDirectChildrenOnly))
        delete window;
    if (m_manager)
        zwlr_foreign_toplevel_manager_v1_destroy(m_manager);
    if (m_shell)
        serene_shell_v1_destroy(m_shell);
    if (m_registry)
        wl_registry_destroy(m_registry);
}

void ShellClient::AddWindow(zwlr_foreign_toplevel_handle_v1* handle) { new ShellWindow(*this, handle); }

void ShellClient::SwitchWorkspace(int index)
{
    if (m_shell)
        serene_shell_v1_switch_workspace(m_shell, std::uint32_t(index));
    Flush();
}

void ShellClient::ReloadTheme()
{
    if (m_shell)
        serene_shell_v1_reload_theme(m_shell);
    Flush();
}

void ShellClient::LogOut()
{
    if (m_shell)
        serene_shell_v1_log_out(m_shell);
    Flush();
}

}

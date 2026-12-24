// SPDX-License-Identifier: BSD-2-Clause
#include "ShellProtocol.h"

#include "Toplevel.h"

#include "SereneShellV1-protocol.h"

namespace Serene {

static ShellProtocol* From(wl_resource* resource) { return static_cast<ShellProtocol*>(wl_resource_get_user_data(resource)); }

static struct serene_shell_v1_interface const s_implementation = {
    .destroy = [](wl_client*, wl_resource* resource) { wl_resource_destroy(resource); },
    .switch_workspace = [](wl_client*, wl_resource* resource, std::uint32_t index) {
        if (auto* shell = From(resource); shell && index < std::uint32_t(shell->GetServer().WorkspaceCount()))
            shell->GetServer().SwitchWorkspace(int(index));
    },
    .set_toplevel_workspace = [](wl_client*, wl_resource* resource, wl_resource* handle, std::uint32_t index) {
        auto* shell = From(resource);
        if (!shell || index >= std::uint32_t(shell->GetServer().WorkspaceCount()))
            return;
        // Null once the window is gone; the client may not know yet.
        auto const* foreign = wl_resource_get_user_data(handle);
        for (auto const& toplevel : shell->GetServer().Toplevels()) {
            if (foreign && toplevel->ForeignHandle() == foreign)
                toplevel->SetWorkspace(int(index));
        }
    },
    .reload_theme = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->GetServer().ReloadTheme();
    },
    .log_out = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->GetServer().Quit();
    },
};

ShellProtocol::ShellProtocol(Server& server)
    : m_server(server)
    , m_global(wl_global_create(server.Display(), &serene_shell_v1_interface, 1, this, Bind))
{
}

ShellProtocol::~ShellProtocol()
{
    for (auto* resource : m_resources)
        wl_resource_set_user_data(resource, nullptr);
    wl_global_destroy(m_global);
}

void ShellProtocol::Bind(wl_client* client, void* data, std::uint32_t version, std::uint32_t id)
{
    auto* self = static_cast<ShellProtocol*>(data);
    auto* resource = wl_resource_create(client, &serene_shell_v1_interface, int(version), id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &s_implementation, self, [](wl_resource* r) {
        if (auto* shell = From(r))
            std::erase(shell->m_resources, r);
    });
    self->m_resources.push_back(resource);
    serene_shell_v1_send_workspace_count(resource, std::uint32_t(self->m_server.WorkspaceCount()));
    serene_shell_v1_send_current_workspace(resource, std::uint32_t(self->m_server.CurrentWorkspace()));
}

void ShellProtocol::WorkspaceChanged()
{
    for (auto* resource : m_resources)
        serene_shell_v1_send_current_workspace(resource, std::uint32_t(m_server.CurrentWorkspace()));
}

void ShellProtocol::RequestSystemMenu()
{
    for (auto* resource : m_resources)
        serene_shell_v1_send_system_menu_requested(resource);
}

void ShellProtocol::ThemeChanged()
{
    for (auto* resource : m_resources)
        serene_shell_v1_send_theme_changed(resource);
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "ShellProtocol.h"

#include "Curtain.h"

#include "Popup.h"
#include "PowerSaver.h"

#include "GlassSheet.h"
#include "Input.h"
#include "Output.h"
#include "SessionLock.h"
#include "Toplevel.h"

#include "VitreShellV1-protocol.h"

#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <utility>
#include <unistd.h>

namespace Vitre {

static ShellProtocol* From(wl_resource* resource) { return static_cast<ShellProtocol*>(wl_resource_get_user_data(resource)); }

// A file without a name
static int FileWith(std::vector<std::uint32_t> const& pixels)
{
    auto const* directory = std::getenv("XDG_RUNTIME_DIR");
    auto name = std::string(directory && *directory ? directory : "/tmp") + "/vitre32-icon-XXXXXX";
    int const file = ::mkstemp(name.data());
    if (file < 0)
        return -1;
    ::unlink(name.c_str());
    auto const size = pixels.size() * sizeof(pixels[0]);
    if (::write(file, pixels.data(), size) == ssize_t(size))
        return file;
    ::close(file);
    return -1;
}

static void SendIcon(wl_resource* resource, wl_resource* handle, OwnIcon const& icon)
{
    bool isFirst = true;
    for (auto const& picture : icon.Pictures()) {
        int const file = FileWith(picture.pixels);
        if (file < 0)
            return;
        vitre_shell_v1_send_toplevel_icon(resource, handle, std::exchange(isFirst, false), std::uint32_t(picture.width), std::uint32_t(picture.height), file);
        ::close(file); // libwayland has a copy
    }
}

static struct vitre_shell_v1_interface const s_implementation = {
    .destroy = [](wl_client*, wl_resource* resource) { wl_resource_destroy(resource); },
    .switch_workspace = [](wl_client*, wl_resource* resource, std::uint32_t index) {
        if (auto* shell = From(resource); shell && index < std::uint32_t(shell->GetServer().WorkspaceCount()))
            shell->GetServer().SwitchWorkspace(int(index));
    },
    .set_toplevel_workspace = [](wl_client*, wl_resource* resource, wl_resource* handle, std::uint32_t index) {
        auto* shell = From(resource);
        if (!shell || index >= std::uint32_t(shell->GetServer().WorkspaceCount()))
            return;
        if (auto* toplevel = shell->ToplevelOf(handle))
            toplevel->SetWorkspace(int(index));
    },
    .reload_theme = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->GetServer().ReloadTheme();
    },
    .log_out = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->GetServer().LogOut();
    },
    .toggle_show_desktop = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->GetServer().ToggleShowDesktop();
    },
    .lock = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->RequestLock();
    },
    .watch_monitors = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->WatchMonitors(resource);
    },
    .set_monitor = [](wl_client*, wl_resource* resource, char const* name, std::int32_t width, std::int32_t height, std::int32_t refresh, wl_fixed_t scale, std::int32_t x, std::int32_t y) {
        if (auto* shell = From(resource))
            shell->PrepareMonitor(resource, { name, width, height, refresh, float(wl_fixed_to_double(scale)), std::pair(x, y) });
    },
    .apply_monitors = [](wl_client*, wl_resource* resource, char const* main) {
        if (auto* shell = From(resource))
            shell->ApplyMonitors(resource, main);
    },
    .get_active_output = [](wl_client*, wl_resource* resource) {
        auto* shell = From(resource);
        auto const* output = shell ? shell->GetServer().OutputUnderCursor() : nullptr;
        vitre_shell_v1_send_active_output(resource, output ? output->Handle()->name : "");
    },
    .set_toplevel_always_on_top = [](wl_client*, wl_resource* resource, wl_resource* handle, std::uint32_t on) {
        auto* shell = From(resource);
        if (auto* toplevel = shell ? shell->ToplevelOf(handle) : nullptr)
            toplevel->SetAlwaysOnTop(on);
    },
    .move_toplevel = [](wl_client*, wl_resource* resource, wl_resource* handle) {
        auto* shell = From(resource);
        if (auto* toplevel = shell ? shell->ToplevelOf(handle) : nullptr)
            shell->GetServer().GetInput().MoveWithPointer(*toplevel);
    },
    .get_toplevel_state = [](wl_client*, wl_resource* resource, wl_resource* handle) {
        auto* shell = From(resource);
        if (auto const* toplevel = shell ? shell->ToplevelOf(handle) : nullptr)
            shell->SendToplevelState(resource, handle, *toplevel);
    },
    .grab_key = [](wl_client*, wl_resource* resource, std::uint32_t id, std::uint32_t modifiers, std::uint32_t keysym) {
        if (auto* shell = From(resource))
            shell->GrabKey(resource, id, modifiers, keysym);
    },
    .ungrab_key = [](wl_client*, wl_resource* resource, std::uint32_t id) {
        if (auto* shell = From(resource))
            shell->UngrabKey(resource, id);
    },
    .mark_dialog = [](wl_client*, wl_resource* resource, wl_resource* surface) {
        auto* shell = From(resource);
        if (auto* toplevel = shell ? shell->GetServer().ToplevelFor(wlr_surface_from_resource(surface)) : nullptr)
            toplevel->MarkAsDialog();
    },
    .set_popup_effect = [](wl_client*, wl_resource*, wl_resource* surface, std::uint32_t effect) {
        if (auto* popup = Popup::For(wlr_surface_from_resource(surface)))
            popup->SetEffect(effect == VITRE_SHELL_V1_POPUP_EFFECT_RISE ? Popup::Effect::Rise : effect == VITRE_SHELL_V1_POPUP_EFFECT_DROPDOWN ? Popup::Effect::Dropdown : Popup::Effect::None);
    },
    .arrange_windows = [](wl_client*, wl_resource* resource, std::uint32_t arrangement) {
        auto* shell = From(resource);
        if (shell && arrangement <= VITRE_SHELL_V1_ARRANGEMENT_TILE_VERTICALLY)
            shell->GetServer().ArrangeWindows(Server::Arrangement(arrangement));
    },
    .set_popup_choice = [](wl_client*, wl_resource*, wl_resource* surface, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) {
        if (auto* popup = Popup::For(wlr_surface_from_resource(surface)))
            popup->SetChoice({ x, y, width, height });
    },
    .place_in_corner = [](wl_client*, wl_resource* resource, wl_resource* surface) {
        auto* shell = From(resource);
        if (auto* toplevel = shell ? shell->GetServer().ToplevelFor(wlr_surface_from_resource(surface)) : nullptr)
            toplevel->PlaceInCorner();
    },
    .kill_toplevel = [](wl_client*, wl_resource* resource, wl_resource* handle) {
        if (auto* shell = From(resource))
            shell->Kill(resource, handle);
    },
    .check_toplevel = [](wl_client*, wl_resource* resource, wl_resource* handle) {
        auto* shell = From(resource);
        if (auto* toplevel = shell ? shell->ToplevelOf(handle) : nullptr)
            vitre_shell_v1_send_toplevel_status(resource, handle, std::uint32_t(toplevel->ProcessId()), toplevel->IsResponding());
    },
    .set_power_source = [](wl_client*, wl_resource* resource, std::uint32_t onBattery) {
        if (auto* shell = From(resource))
            shell->GetServer().Power().SetOnBattery(onBattery);
    },
    .set_ending = [](wl_client*, wl_resource* resource, std::uint32_t ending) {
        if (auto* shell = From(resource); shell && ending <= VITRE_SHELL_V1_ENDING_FROZEN)
            shell->GetServer().SetEnding(Server::Ending(ending));
    },
    .set_glass = [](wl_client*, wl_resource* resource, wl_resource* surface, std::uint32_t kind, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height, std::uint32_t corner, std::uint32_t lowerCorner) {
        if (auto* shell = From(resource); shell && kind <= VITRE_SHELL_V1_GLASS_INACTIVE_WINDOW)
            shell->Effects().SetGlass(wlr_surface_from_resource(surface), SurfaceEffects::Kind(kind), { x, y, std::max(0, width), std::max(0, height) }, int(std::min(corner, 100u)), lowerCorner != 0);
    },
    .show_thumbnail = [](wl_client*, wl_resource* resource, wl_resource* surface, wl_resource* handle, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) {
        if (auto* shell = From(resource))
            shell->Effects().ShowThumbnail(wlr_surface_from_resource(surface), handle ? shell->ToplevelOf(handle) : nullptr, { x, y, std::max(0, width), std::max(0, height) });
    },
    .get_toplevel_size = [](wl_client*, wl_resource* resource, wl_resource* handle) {
        auto* shell = From(resource);
        if (auto const* toplevel = shell ? shell->ToplevelOf(handle) : nullptr)
            vitre_shell_v1_send_toplevel_size(resource, handle, std::uint32_t(std::max(0, toplevel->Geometry().width)), std::uint32_t(std::max(0, toplevel->Geometry().height)));
    },
    .set_curtain = [](wl_client*, wl_resource* resource, std::uint32_t closed) {
        auto* shell = From(resource);
        if (!shell)
            return;
        auto& curtain = shell->GetServer().GetCurtain();
        if (closed != 1) {
            curtain.Open(closed == 2);
            return;
        }
        curtain.Close([shell, resource] {
            if (shell->IsBound(resource))
                vitre_shell_v1_send_curtain_closed(resource);
        });
    },
    .add_thumbnail = [](wl_client*, wl_resource* resource, wl_resource* surface, wl_resource* handle, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) {
        if (auto* shell = From(resource))
            shell->Effects().ShowThumbnail(wlr_surface_from_resource(surface), shell->ToplevelOf(handle), { x, y, std::max(0, width), std::max(0, height) }, true);
    },
    .peek = [](wl_client*, wl_resource* resource, wl_resource* handle) {
        auto* shell = From(resource);
        auto* toplevel = shell && handle ? shell->ToplevelOf(handle) : nullptr;
        if (shell && (toplevel || !handle))
            shell->GetServer().GetPeek().Show(toplevel);
    },
    .stop_peek = [](wl_client*, wl_resource* resource) {
        if (auto* shell = From(resource))
            shell->GetServer().GetPeek().Hide();
    },
    .place_by_tray = [](wl_client*, wl_resource* resource, wl_resource* surface) {
        auto* shell = From(resource);
        if (auto* toplevel = shell ? shell->GetServer().ToplevelFor(wlr_surface_from_resource(surface)) : nullptr)
            toplevel->PlaceByTray();
    },
    .add_faint_thumbnail = [](wl_client*, wl_resource* resource, wl_resource* surface, wl_resource* handle, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height, std::uint32_t opacity) {
        if (auto* shell = From(resource))
            shell->Effects().ShowThumbnail(wlr_surface_from_resource(surface), shell->ToplevelOf(handle), { x, y, std::max(0, width), std::max(0, height) }, true, std::min(opacity, 255u) / 255.0);
    },
    .get_toplevel_icon = [](wl_client*, wl_resource* resource, wl_resource* handle) {
        auto* shell = From(resource);
        if (auto const* toplevel = shell ? shell->ToplevelOf(handle) : nullptr)
            SendIcon(resource, handle, toplevel->GetOwnIcon());
    },
    .set_magnification = [](wl_client*, wl_resource* resource, std::uint32_t percent) {
        if (auto* shell = From(resource))
            shell->Magnify(resource, std::clamp(percent, 100u, 1600u) / 100.0);
    },
    .keep_awake = [](wl_client*, wl_resource* resource, std::uint32_t isWanted) {
        if (auto* shell = From(resource))
            shell->KeepAwake(resource, isWanted);
    },
    .follow_place = [](wl_client* client, wl_resource* resource, wl_resource* surface, std::uint32_t hasPlace, std::int32_t x, std::int32_t y) {
        auto* shell = From(resource);
        if (auto* toplevel = shell && ShellProtocol::IsOwnProgram(client) ? shell->GetServer().ToplevelFor(wlr_surface_from_resource(surface)) : nullptr)
            toplevel->FollowPlace(hasPlace ? std::optional { std::pair { x, y } } : std::nullopt);
    },
    .stay_above = [](wl_client* client, wl_resource* resource, wl_resource* surface, std::uint32_t isWanted) {
        auto* shell = From(resource);
        if (auto* toplevel = shell && ShellProtocol::IsOwnProgram(client) ? shell->GetServer().ToplevelFor(wlr_surface_from_resource(surface)) : nullptr)
            toplevel->StayAbove(isWanted);
    },
    .find_windows = [](wl_client* client, wl_resource* resource) {
        auto* shell = From(resource);
        if (shell && ShellProtocol::IsOwnProgram(client)) {
            for (auto const& area : shell->GetServer().WindowAreas(client))
                vitre_shell_v1_send_window_area(resource, area.x, area.y, area.width, area.height);
        }
        vitre_shell_v1_send_window_areas_done(resource);
    },
};

ShellProtocol::ShellProtocol(Server& server)
    : m_server(server)
    , m_effects(server)
    , m_global(wl_global_create(server.Display(), &vitre_shell_v1_interface, 22, this, Bind))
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
    auto* resource = wl_resource_create(client, &vitre_shell_v1_interface, int(version), id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &s_implementation, self, [](wl_resource* r) {
        if (auto* shell = From(r))
            shell->Forget(r);
    });
    self->m_resources.push_back(resource);
    self->SendWorkspaces(resource);
    if (version >= VITRE_SHELL_V1_MAIN_OUTPUT_SINCE_VERSION && !self->m_mainOutput.empty())
        vitre_shell_v1_send_main_output(resource, self->m_mainOutput.c_str());
    if (version >= VITRE_SHELL_V1_EFFECTS_SINCE_VERSION) {
        auto const& renderer = self->m_server.GetSceneRenderer();
        vitre_shell_v1_send_effects(resource, (renderer.CanDrawGlass() ? std::uint32_t(VITRE_SHELL_V1_EFFECTS_GLASS | VITRE_SHELL_V1_EFFECTS_GLASS_IN_WINDOWS) : 0u) | (renderer.CanDrawPictures() ? std::uint32_t(VITRE_SHELL_V1_EFFECTS_THUMBNAILS) : 0u));
    }
    // The lock program crashed, and this may be the next one.
    if (version >= VITRE_SHELL_V1_LOCK_REQUESTED_SINCE_VERSION && self->m_server.Lock().IsAbandoned())
        vitre_shell_v1_send_lock_requested(resource);
}

void ShellProtocol::Magnify(wl_resource* by, double factor)
{
    m_magnifier = by;
    m_server.SetMagnification(factor);
}

void ShellProtocol::Forget(wl_resource* resource)
{
    std::erase(m_resources, resource);
    if (std::erase(m_awake, resource))
        m_server.UpdateIdleInhibitors();
    if (m_magnifier == resource)
        Magnify(nullptr, 1);
    std::erase(m_monitorWatchers, resource);
    m_preparedMonitors.erase(resource);
    std::erase_if(m_keyGrabs, [&](auto const& grab) { return grab.resource == resource; });
}

void ShellProtocol::SendWorkspaces(wl_resource* resource)
{
    if (wl_resource_get_version(resource) >= VITRE_SHELL_V1_WORKSPACE_GRID_SINCE_VERSION)
        vitre_shell_v1_send_workspace_grid(resource, std::uint32_t(m_server.WorkspaceRows()), std::uint32_t(m_server.WorkspaceColumns()));
    vitre_shell_v1_send_workspace_count(resource, std::uint32_t(m_server.WorkspaceCount()));
    vitre_shell_v1_send_current_workspace(resource, std::uint32_t(m_server.CurrentWorkspace()));
}

void ShellProtocol::WorkspacesChanged()
{
    for (auto* resource : m_resources)
        SendWorkspaces(resource);
}

void ShellProtocol::OutputsChanged()
{
    auto const* main = m_server.GetMonitors().Main();
    if (std::string const name = main ? main->Handle()->name : ""; name != m_mainOutput) {
        m_mainOutput = name;
        for (auto* resource : m_resources) {
            if (main && wl_resource_get_version(resource) >= VITRE_SHELL_V1_MAIN_OUTPUT_SINCE_VERSION)
                vitre_shell_v1_send_main_output(resource, name.c_str());
        }
    }
    for (auto* resource : m_monitorWatchers)
        SendMonitors(resource);
}

void ShellProtocol::WatchMonitors(wl_resource* resource)
{
    if (std::find(m_monitorWatchers.begin(), m_monitorWatchers.end(), resource) == m_monitorWatchers.end())
        m_monitorWatchers.push_back(resource);
    SendMonitors(resource);
}

void ShellProtocol::SendMonitors(wl_resource* resource)
{
    for (auto const& output : m_server.Outputs()) {
        auto const* handle = output->Handle();
        vitre_shell_v1_send_monitor(resource, handle->name, handle->description ? handle->description : handle->name, handle->phys_width, handle->phys_height);
        wlr_output_mode* mode = nullptr;
        wl_list_for_each(mode, &handle->modes, link)
            vitre_shell_v1_send_monitor_mode(resource, mode->width, mode->height, mode->refresh);
        auto const now = Monitors::Current(*output);
        vitre_shell_v1_send_monitor_state(resource, now.width, now.height, now.refresh, wl_fixed_from_double(double(now.scale)), now.position->first, now.position->second);
    }
    vitre_shell_v1_send_monitors_done(resource);
}

void ShellProtocol::PrepareMonitor(wl_resource* resource, Monitors::Setup setup)
{
    setup.scale = setup.scale >= 0.5f && setup.scale <= 4 ? setup.scale : 1;
    auto& prepared = m_preparedMonitors[resource];
    if (prepared.size() < 32)
        prepared.push_back(std::move(setup));
}

void ShellProtocol::ApplyMonitors(wl_resource* resource, std::string const& main)
{
    auto const prepared = std::exchange(m_preparedMonitors[resource], {});
    vitre_shell_v1_send_monitors_applied(resource, m_server.GetMonitors().Apply(prepared, main));
}

bool ShellProtocol::RequestScreenshot(Screenshot kind)
{
    bool sent = false;
    int const since = kind == Screenshot::RegionToClipboard ? VITRE_SHELL_V1_SCREENSHOT_REGION_TO_CLIPBOARD_SINCE_VERSION
                                                            : VITRE_SHELL_V1_SCREENSHOT_REQUESTED_SINCE_VERSION;
    for (auto* resource : m_resources) {
        if (wl_resource_get_version(resource) < since)
            continue;
        vitre_shell_v1_send_screenshot_requested(resource, std::uint32_t(kind));
        sent = true;
    }
    return sent;
}

void ShellProtocol::WorkspaceChanged()
{
    for (auto* resource : m_resources)
        vitre_shell_v1_send_current_workspace(resource, std::uint32_t(m_server.CurrentWorkspace()));
}

void ShellProtocol::RequestSystemMenu()
{
    for (auto* resource : m_resources)
        vitre_shell_v1_send_system_menu_requested(resource);
}

void ShellProtocol::SendShortcut(Shortcut shortcut)
{
    auto const since = shortcut > Shortcut::Security ? VITRE_SHELL_V1_SHORTCUT_POWER_BUTTON_SINCE_VERSION
        : shortcut == Shortcut::Security ? VITRE_SHELL_V1_SHORTCUT_SECURITY_SINCE_VERSION : VITRE_SHELL_V1_SHORTCUT_PRESSED_SINCE_VERSION;
    for (auto* resource : m_resources) {
        if (wl_resource_get_version(resource) >= since)
            vitre_shell_v1_send_shortcut_pressed(resource, std::uint32_t(shortcut));
    }
}

void ShellProtocol::Staying()
{
    for (auto* resource : m_resources) {
        if (wl_resource_get_version(resource) >= VITRE_SHELL_V1_STAYING_SINCE_VERSION)
            vitre_shell_v1_send_staying(resource);
    }
}

void ShellProtocol::LoggingOut()
{
    for (auto* resource : m_resources) {
        if (wl_resource_get_version(resource) >= VITRE_SHELL_V1_LOGGING_OUT_SINCE_VERSION)
            vitre_shell_v1_send_logging_out(resource);
    }
}

bool ShellProtocol::SendVolumeKey(VolumeKey key)
{
    bool sent = false;
    for (auto* resource : m_resources) {
        if (wl_resource_get_version(resource) < VITRE_SHELL_V1_VOLUME_KEY_SINCE_VERSION)
            continue;
        vitre_shell_v1_send_volume_key(resource, std::uint32_t(key));
        sent = true;
    }
    return sent;
}

bool ShellProtocol::RequestLock()
{
    bool sent = false;
    for (auto* resource : m_resources) {
        if (wl_resource_get_version(resource) < VITRE_SHELL_V1_LOCK_REQUESTED_SINCE_VERSION)
            continue;
        vitre_shell_v1_send_lock_requested(resource);
        sent = true;
    }
    return sent;
}

void ShellProtocol::ThemeChanged()
{
    for (auto* resource : m_resources)
        vitre_shell_v1_send_theme_changed(resource);
}

Toplevel* ShellProtocol::ToplevelOf(wl_resource* handle) const
{
    // Null once the window is gone; the client may not know yet.
    auto const* foreign = wl_resource_get_user_data(handle);
    for (auto const& toplevel : m_server.Toplevels()) {
        if (foreign && toplevel->ForeignHandle() == foreign)
            return toplevel.get();
    }
    return nullptr;
}

void ShellProtocol::SendToplevelState(wl_resource* resource, wl_resource* handle, Toplevel const& toplevel)
{
    vitre_shell_v1_send_toplevel_state(resource, handle, (toplevel.IsAlwaysOnTop() ? 1u : 0u) | (toplevel.IsDialogOfAnother() ? 2u : 0u));
}

// Anything else could listen to all typing, unnoticed. Without a way to tell,
// everyone may, as on X11.
bool ShellProtocol::IsOwnProgram([[maybe_unused]] wl_client* client, [[maybe_unused]] char const* except)
{
#ifdef __linux__
    pid_t pid = 0;
    wl_client_get_credentials(client, &pid, nullptr, nullptr);
    // This one has made the connection of Xwayland itself, and with it that of all programs
    // of X11.
    if (pid == ::getpid())
        return false;
    std::error_code ec;
    auto const own = std::filesystem::read_symlink("/proc/self/exe", ec);
    auto const other = std::filesystem::read_symlink("/proc/" + std::to_string(pid) + "/exe", ec);
    return !ec && own.parent_path() == other.parent_path() && !(except && other.filename() == except);
#else
    return true;
#endif
}

void ShellProtocol::KeepAwake(wl_resource* by, bool isWanted)
{
    std::erase(m_awake, by);
    if (isWanted)
        m_awake.push_back(by);
    m_server.UpdateIdleInhibitors();
}

void ShellProtocol::PlaceChanged(Toplevel const& toplevel)
{
    auto const* surface = toplevel.Surface();
    for (auto* resource : m_resources) {
        if (surface && wl_resource_get_client(resource) == wl_resource_get_client(surface->resource) && wl_resource_get_version(resource) >= VITRE_SHELL_V1_WINDOW_PLACE_SINCE_VERSION)
            vitre_shell_v1_send_window_place(resource, surface->resource, toplevel.X(), toplevel.Y());
    }
}

void ShellProtocol::AttentionChanged(Toplevel const& toplevel)
{
    if (!toplevel.ForeignHandle())
        return;
    wl_resource* handle = nullptr;
    wl_resource_for_each(handle, &toplevel.ForeignHandle()->resources)
    {
        for (auto* resource : m_resources) {
            if (wl_resource_get_client(resource) == wl_resource_get_client(handle) && wl_resource_get_version(resource) >= VITRE_SHELL_V1_TOPLEVEL_ATTENTION_SINCE_VERSION)
                vitre_shell_v1_send_toplevel_attention(resource, handle, toplevel.WantsAttention());
        }
    }
}

void ShellProtocol::IconChanged(Toplevel const& toplevel)
{
    if (!toplevel.ForeignHandle())
        return;
    wl_resource* handle = nullptr;
    wl_resource_for_each(handle, &toplevel.ForeignHandle()->resources)
    {
        for (auto* resource : m_resources) {
            if (wl_resource_get_client(resource) == wl_resource_get_client(handle) && wl_resource_get_version(resource) >= VITRE_SHELL_V1_TOPLEVEL_ICON_SINCE_VERSION)
                SendIcon(resource, handle, toplevel.GetOwnIcon());
        }
    }
}

bool ShellProtocol::AskAboutHanging(Toplevel const& toplevel)
{
    bool isAsked = false;
    wl_resource* handle = nullptr;
    if (!toplevel.ForeignHandle())
        return false;
    wl_resource_for_each(handle, &toplevel.ForeignHandle()->resources)
    {
        for (auto* resource : m_resources) {
            if (wl_resource_get_client(resource) == wl_resource_get_client(handle) && wl_resource_get_version(resource) >= VITRE_SHELL_V1_TOPLEVEL_HANGS_SINCE_VERSION && IsOwnProgram(wl_resource_get_client(resource))) {
                vitre_shell_v1_send_toplevel_hangs(resource, handle);
                isAsked = true;
            }
        }
    }
    return isAsked;
}

void ShellProtocol::ToplevelChanged(Toplevel const& toplevel)
{
    if (!toplevel.ForeignHandle())
        return;
    wl_resource* handle = nullptr;
    wl_resource_for_each(handle, &toplevel.ForeignHandle()->resources)
    {
        for (auto* resource : m_resources) {
            if (wl_resource_get_client(resource) == wl_resource_get_client(handle) && wl_resource_get_version(resource) >= VITRE_SHELL_V1_TOPLEVEL_STATE_SINCE_VERSION)
                SendToplevelState(resource, handle, toplevel);
        }
    }
}

void ShellProtocol::Kill(wl_resource* resource, wl_resource* handle)
{
    auto* toplevel = ToplevelOf(handle);
    if (!toplevel)
        return;
    pid_t asking = 0;
    wl_client_get_credentials(wl_resource_get_client(resource), &asking, nullptr, nullptr);
    if (!IsOwnProgram(wl_resource_get_client(resource))) {
        wlr_log(WLR_ERROR, "Refused to let another program end one");
        return;
    }
    // Unknown for some windows of X11 programs on other computers.
    pid_t const pid = toplevel->ProcessId();
    if (pid <= 1 || pid == ::getpid() || pid == asking || ::kill(pid, SIGKILL) != 0)
        toplevel->Close();
}

void ShellProtocol::GrabKey(wl_resource* resource, std::uint32_t id, std::uint32_t modifiers, std::uint32_t keysym)
{
    UngrabKey(resource, id);
    if (!keysym || m_keyGrabs.size() >= 1000)
        return;
    if (!IsOwnProgram(wl_resource_get_client(resource))) {
        wlr_log(WLR_ERROR, "Refused to let another program listen to keys");
        return;
    }
    std::uint32_t wanted = 0;
    for (auto const& [flag, modifier] : { std::pair(VITRE_SHELL_V1_MODIFIERS_SHIFT, WLR_MODIFIER_SHIFT), std::pair(VITRE_SHELL_V1_MODIFIERS_CONTROL, WLR_MODIFIER_CTRL),
             std::pair(VITRE_SHELL_V1_MODIFIERS_ALT, WLR_MODIFIER_ALT), std::pair(VITRE_SHELL_V1_MODIFIERS_SUPER, WLR_MODIFIER_LOGO) }) {
        if (modifiers & std::uint32_t(flag))
            wanted |= std::uint32_t(modifier);
    }
    m_keyGrabs.push_back({ resource, id, wanted, xkb_keysym_to_lower(keysym) });
}

void ShellProtocol::UngrabKey(wl_resource* resource, std::uint32_t id)
{
    std::erase_if(m_keyGrabs, [&](auto const& grab) { return grab.resource == resource && grab.id == id; });
}

bool ShellProtocol::KeyPressed(std::uint32_t code, std::uint32_t modifiers, std::uint32_t keysym, std::uint32_t time)
{
    modifiers &= WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO;
    bool found = false;
    for (auto& grab : m_keyGrabs) {
        if (grab.modifiers != modifiers || grab.keysym != xkb_keysym_to_lower(keysym))
            continue;
        found = true;
        if (grab.pressedCode)
            continue; // known by its other name already
        grab.pressedCode = code;
        vitre_shell_v1_send_grabbed_key(grab.resource, grab.id, 1, time);
    }
    // Push to talk may be a letter or Ctrl, which must still work elsewhere.
    bool const isModifier = keysym >= XKB_KEY_Shift_L && keysym <= XKB_KEY_Hyper_R;
    bool const types = !(modifiers & ~std::uint32_t(WLR_MODIFIER_SHIFT)) && xkb_keysym_to_utf32(keysym) >= 0x20 && xkb_keysym_to_utf32(keysym) != 0x7f;
    return found && !isModifier && !types;
}

void ShellProtocol::KeyReleased(std::uint32_t code, std::uint32_t time)
{
    for (auto& grab : m_keyGrabs) {
        if (grab.pressedCode == code && code) {
            grab.pressedCode = 0;
            vitre_shell_v1_send_grabbed_key(grab.resource, grab.id, 0, time);
        }
    }
}

void ShellProtocol::ReleaseGrabbedKeys()
{
    timespec now {};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    for (auto const& grab : std::vector(m_keyGrabs))
        KeyReleased(grab.pressedCode, std::uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000));
}

}

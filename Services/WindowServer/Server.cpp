// SPDX-License-Identifier: BSD-2-Clause
#include "Server.h"

#include "Input.h"
#include "LayerSurface.h"
#include "Output.h"
#include "Popup.h"
#include "PopupMenu.h"
#include "Shadow.h"
#include "ShellProtocol.h"
#include "Toplevel.h"
#include "XdgToplevel.h"
#include "Xwayland.h"

#include <LibSereneCore/ConfigFile.h>
#include <LibSereneCore/XdgPaths.h>

#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace Serene {

static constexpr int s_themePollInterval = 1000; // milliseconds

Server::Server(Options options)
    : m_options(std::move(options))
{
    LoadAppearance();
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_workspaceCount = std::clamp(settings.GetInt("Workspaces", "Count").value_or(4), 1, 16);
}

Server::~Server()
{
    if (!m_display)
        return;
    if (m_child > 0)
        ::kill(m_child, SIGTERM);
    m_xwayland.reset();
    wl_display_destroy_clients(m_display);
    CloseMenu();
    for (auto* source : m_eventSources)
        wl_event_source_remove(source);
    m_shell.reset();
    m_input.reset();
    for (auto* listener : { &m_newOutput, &m_layoutChange, &m_newToplevel, &m_newPopup, &m_newLayerSurface, &m_newDecoration,
             &m_newLegacyDecoration, &m_requestActivate, &m_applyOutputs, &m_testOutputs })
        listener->Disconnect();
    // The backend destroys the outputs, which then remove themselves.
    if (m_backend)
        wlr_backend_destroy(m_backend);
    m_outputs.clear();
    if (m_scene)
        wlr_scene_node_destroy(&m_scene->tree.node);
    if (m_allocator)
        wlr_allocator_destroy(m_allocator);
    if (m_renderer)
        wlr_renderer_destroy(m_renderer);
    wl_display_destroy(m_display);
}

bool Server::Start()
{
    m_display = wl_display_create();
    auto* loop = wl_display_get_event_loop(m_display);
    m_backend = wlr_backend_autocreate(loop, &m_session);
    if (!m_backend) {
        wlr_log(WLR_ERROR, "Could not create a backend");
        return false;
    }
    m_renderer = wlr_renderer_autocreate(m_backend);
    if (!m_renderer || !wlr_renderer_init_wl_display(m_renderer, m_display)) {
        wlr_log(WLR_ERROR, "Could not create a renderer");
        return false;
    }
    m_allocator = wlr_allocator_autocreate(m_backend, m_renderer);
    if (!m_allocator) {
        wlr_log(WLR_ERROR, "Could not create an allocator");
        return false;
    }

    CreateGlobals();

    auto const quit = [](int, void* data) {
        static_cast<Server*>(data)->Quit();
        return 0;
    };
    m_eventSources.push_back(wl_event_loop_add_signal(loop, SIGINT, quit, this));
    m_eventSources.push_back(wl_event_loop_add_signal(loop, SIGTERM, quit, this));
    m_eventSources.push_back(wl_event_loop_add_signal(loop, SIGHUP, [](int, void* data) {
        static_cast<Server*>(data)->ReloadTheme();
        return 0; }, this));
    m_eventSources.push_back(wl_event_loop_add_signal(loop, SIGCHLD, [](int, void* data) {
        static_cast<Server*>(data)->ChildExited();
        return 0; }, this));
    // Polling needs no inotify or kqueue, and a stat() per second costs nothing.
    m_themeTimer = wl_event_loop_add_timer(loop, [](void* data) {
        auto* self = static_cast<Server*>(data);
        if (self->ThemeSignature() != self->m_themeSignature)
            self->ReloadTheme();
        wl_event_source_timer_update(self->m_themeTimer, s_themePollInterval);
        return 0; }, this);
    wl_event_source_timer_update(m_themeTimer, s_themePollInterval);
    m_eventSources.push_back(m_themeTimer);

    if (m_options.allowVirtualInput) {
        // For tests: SIGUSR1 unplugs the headless outputs for a moment, as
        // switching to another console may do with real ones.
        m_replugTimer = wl_event_loop_add_timer(loop, [](void* data) {
            wlr_multi_for_each_backend(static_cast<Server*>(data)->m_backend, [](wlr_backend* backend, void*) {
                if (wlr_backend_is_headless(backend))
                    wlr_headless_add_output(backend, 1280, 720); }, nullptr);
            return 0; }, this);
        m_eventSources.push_back(m_replugTimer);
        m_eventSources.push_back(wl_event_loop_add_signal(loop, SIGUSR1, [](int, void* data) {
            static_cast<Server*>(data)->ReplugOutputs();
            return 0; }, this));
    }

    if (!m_options.socket.empty()) {
        if (wl_display_add_socket(m_display, m_options.socket.c_str()) != 0) {
            wlr_log(WLR_ERROR, "Could not open the socket %s", m_options.socket.c_str());
            return false;
        }
    } else if (auto const* name = wl_display_add_socket_auto(m_display)) {
        m_options.socket = name;
    } else {
        wlr_log(WLR_ERROR, "Could not open a socket. Is XDG_RUNTIME_DIR set?");
        return false;
    }

    if (!wlr_backend_start(m_backend)) {
        wlr_log(WLR_ERROR, "Could not start the backend");
        return false;
    }
    // Only now: the backend itself may have needed the outer display.
    ::setenv("WAYLAND_DISPLAY", m_options.socket.c_str(), 1);
    if (m_xwayland)
        ::setenv("DISPLAY", m_xwayland->DisplayName(), 1);
    else
        ::unsetenv("DISPLAY"); // the one of a desktop around this one
    wlr_log(WLR_INFO, "Running on WAYLAND_DISPLAY=%s", m_options.socket.c_str());
    // Otherwise once Xwayland is ready, or if that takes suspiciously long.
    if (!m_xwayland) {
        StartCommand();
        return true;
    }
    m_startTimer = wl_event_loop_add_timer(loop, [](void* data) {
        static_cast<Server*>(data)->StartCommand();
        return 0; }, this);
    wl_event_source_timer_update(m_startTimer, 5000);
    m_eventSources.push_back(m_startTimer);
    return true;
}

int Server::Run()
{
    wl_display_run(m_display);
    return m_exitStatus;
}

void Server::CreateGlobals()
{
    auto* compositor = wlr_compositor_create(m_display, 6, m_renderer);
    wlr_subcompositor_create(m_display);
    wlr_data_device_manager_create(m_display);
    wlr_primary_selection_v1_device_manager_create(m_display);
    wlr_data_control_manager_v1_create(m_display);
    wlr_ext_data_control_manager_v1_create(m_display, 1);
    wlr_viewporter_create(m_display);
    wlr_single_pixel_buffer_manager_v1_create(m_display);
    wlr_fractional_scale_manager_v1_create(m_display, 1);
    wlr_presentation_create(m_display, m_backend, 2);
    wlr_screencopy_manager_v1_create(m_display);

    m_outputLayout = wlr_output_layout_create(m_display);
    wlr_xdg_output_manager_v1_create(m_display, m_outputLayout);
    m_scene = wlr_scene_create();
    m_sceneLayout = wlr_scene_attach_output_layout(m_scene, m_outputLayout);
    for (auto& layer : m_layers)
        layer = wlr_scene_tree_create(&m_scene->tree);

    m_newOutput.Connect(m_backend->events.new_output, [this](void* data) {
        m_outputs.push_back(std::make_unique<Output>(*this, static_cast<wlr_output*>(data)));
        OutputsChanged();
    });
    m_layoutChange.Connect(m_outputLayout->events.change, [this](void*) { OutputsChanged(); });
    m_outputManager = wlr_output_manager_v1_create(m_display);
    m_applyOutputs.Connect(m_outputManager->events.apply, [this](void* data) {
        ApplyOutputConfiguration(static_cast<wlr_output_configuration_v1*>(data), false);
    });
    m_testOutputs.Connect(m_outputManager->events.test, [this](void* data) {
        ApplyOutputConfiguration(static_cast<wlr_output_configuration_v1*>(data), true);
    });

    m_input = std::make_unique<Input>(*this);
    if (m_options.allowVirtualInput)
        m_input->EnableVirtualDevices();

    m_foreignToplevels = wlr_foreign_toplevel_manager_v1_create(m_display);
    auto* xdgShell = wlr_xdg_shell_create(m_display, 6);
    m_newToplevel.Connect(xdgShell->events.new_toplevel, [this](void* data) {
        AddToplevel(std::make_unique<XdgToplevel>(*this, static_cast<wlr_xdg_toplevel*>(data)));
    });
    m_newPopup.Connect(xdgShell->events.new_popup, [this](void* data) {
        // Without a parent it belongs to a layer surface, which will tell us.
        if (auto* popup = static_cast<wlr_xdg_popup*>(data); popup->parent)
            new Popup(*this, popup);
    });

    auto* decorations = wlr_xdg_decoration_manager_v1_create(m_display);
    m_newDecoration.Connect(decorations->events.new_toplevel_decoration, [this](void* data) {
        auto* decoration = static_cast<wlr_xdg_toplevel_decoration_v1*>(data);
        if (auto* toplevel = dynamic_cast<XdgToplevel*>(ToplevelFor(decoration->toplevel->base->surface)))
            toplevel->SetDecoration(decoration);
    });
    // The older KDE protocol, which GTK 3 uses.
    auto* legacy = wlr_server_decoration_manager_create(m_display);
    wlr_server_decoration_manager_set_default_mode(legacy, WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
    m_newLegacyDecoration.Connect(legacy->events.new_decoration, [this](void* data) {
        // Listeners that live as long as the decoration.
        struct Legacy {
            WlListener mode;
            WlListener destroy;
        };
        auto* decoration = static_cast<wlr_server_decoration*>(data);
        auto* listeners = new Legacy;
        auto const update = [this, decoration](void*) {
            if (auto* toplevel = dynamic_cast<XdgToplevel*>(ToplevelFor(decoration->surface)))
                toplevel->SetHasLegacyDecoration(decoration->mode == WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
        };
        listeners->mode.Connect(decoration->events.mode, update);
        listeners->destroy.Connect(decoration->events.destroy, [listeners](void*) { delete listeners; });
        update(nullptr);
    });

    auto* layerShell = wlr_layer_shell_v1_create(m_display, 4);
    m_newLayerSurface.Connect(layerShell->events.new_surface, [this](void* data) {
        auto* surface = static_cast<wlr_layer_surface_v1*>(data);
        if (!surface->output) {
            auto const* output = OutputUnderCursor();
            if (!output) {
                wlr_layer_surface_v1_destroy(surface);
                return;
            }
            surface->output = output->Handle();
        }
        m_layerSurfaces.push_back(std::make_unique<LayerSurface>(*this, surface));
    });

    auto* activation = wlr_xdg_activation_v1_create(m_display);
    m_requestActivate.Connect(activation->events.request_activate, [this](void* data) {
        auto const* event = static_cast<wlr_xdg_activation_v1_request_activate_event*>(data);
        // Only on behalf of a user action, so that windows can't steal focus.
        if (auto* toplevel = ToplevelFor(event->surface); toplevel && toplevel->IsMapped() && event->token->seat)
            Focus(toplevel);
    });

    m_shell = std::make_unique<ShellProtocol>(*this);
    m_xwayland = Xwayland::Create(*this, compositor, [this] { StartCommand(); });
}

// Theme

std::string Server::ThemeSignature() const
{
    std::string signature;
    for (auto const& path : { XdgPaths::SettingsFile(), Theme::ActivePath() }) {
        struct stat st {};
        signature += path.string();
        if (::stat(path.c_str(), &st) == 0) {
            signature += ':' + std::to_string(st.st_ino) + ':' + std::to_string(st.st_size) + ':'
                + std::to_string(st.st_mtim.tv_sec) + '.' + std::to_string(st.st_mtim.tv_nsec);
        }
        signature += '\n';
    }
    return signature;
}

void Server::LoadAppearance()
{
    m_themeSignature = ThemeSignature();
    // Keep the old theme if the new one can't be read.
    m_theme = Theme::Load(Theme::ActivePath()).value_or(m_theme);
    m_titleText = std::make_unique<TextRenderer>(true);
    m_menuText = std::make_unique<TextRenderer>(false);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_shadows = settings.GetBool("Appearance", "Shadows").value_or(true) ? ShadowImages::Load() : nullptr;
}

void Server::ReloadTheme()
{
    CloseMenu(); // it uses the old font
    LoadAppearance();
    for (auto const& toplevel : m_toplevels)
        toplevel->RefreshFrame(true);
    for (auto const& output : m_outputs)
        output->Arrange();
    m_shell->ThemeChanged();
}

// Outputs

Output* Server::OutputAt(double x, double y) const
{
    auto* output = wlr_output_layout_output_at(m_outputLayout, x, y);
    return output ? static_cast<Output*>(output->data) : nullptr;
}

Output* Server::OutputUnderCursor() const
{
    if (auto* output = OutputAt(m_input->X(), m_input->Y()))
        return output;
    return m_outputs.empty() ? nullptr : m_outputs.front().get();
}

void Server::RemoveOutput(Output* output)
{
    // Closing a surface removes it from the list.
    std::vector<wlr_layer_surface_v1*> surfaces;
    for (auto const& surface : m_layerSurfaces) {
        if (surface->Handle()->output == output->Handle())
            surfaces.push_back(surface->Handle());
    }
    for (auto* surface : surfaces)
        wlr_layer_surface_v1_destroy(surface);
    std::erase_if(m_outputs, [&](auto const& other) { return other.get() == output; });
    OutputsChanged();
}

void Server::ReplugOutputs()
{
    std::vector<wlr_output*> outputs;
    for (auto const& output : m_outputs) {
        if (wlr_output_is_headless(output->Handle()))
            outputs.push_back(output->Handle());
    }
    for (auto* output : outputs)
        wlr_output_destroy(output);
    if (!outputs.empty())
        wl_event_source_timer_update(m_replugTimer, 300);
}

void Server::OutputsChanged()
{
    auto* configuration = wlr_output_configuration_v1_create();
    for (auto const& output : m_outputs) {
        output->Arrange();
        auto* head = wlr_output_configuration_head_v1_create(configuration, output->Handle());
        auto const area = output->Area();
        head->state.x = area.x;
        head->state.y = area.y;
        head->state.enabled = output->Handle()->enabled;
    }
    wlr_output_manager_v1_set_configuration(m_outputManager, configuration);
    if (m_xwayland)
        m_xwayland->UpdateWorkArea();
}

void Server::ApplyOutputConfiguration(wlr_output_configuration_v1* configuration, bool testOnly)
{
    std::size_t count = 0;
    auto* states = wlr_output_configuration_v1_build_state(configuration, &count);
    bool ok = states && (testOnly ? wlr_backend_test(m_backend, states, count) : wlr_backend_commit(m_backend, states, count));
    for (std::size_t i = 0; i < count; ++i)
        wlr_output_state_finish(&states[i].base);
    std::free(states);

    if (ok && !testOnly) {
        wlr_output_configuration_head_v1* head = nullptr;
        for (auto* link = configuration->heads.next; link != &configuration->heads; link = link->next) {
            head = wl_container_of(link, head, link);
            auto* output = static_cast<Output*>(head->state.output->data);
            if (!output)
                continue;
            if (!head->state.enabled) {
                wlr_output_layout_remove(m_outputLayout, head->state.output);
                continue;
            }
            auto* place = wlr_output_layout_add(m_outputLayout, head->state.output, head->state.x, head->state.y);
            if (place && !wlr_scene_get_scene_output(m_scene, head->state.output))
                ok = false;
        }
    }
    if (ok)
        wlr_output_configuration_v1_send_succeeded(configuration);
    else
        wlr_output_configuration_v1_send_failed(configuration);
    wlr_output_configuration_v1_destroy(configuration);
    if (!testOnly)
        OutputsChanged();
}

// Windows

Toplevel* Server::ToplevelFor(wlr_surface* surface) const
{
    if (!surface)
        return nullptr;
    auto const* root = wlr_surface_get_root_surface(surface);
    for (auto const& toplevel : m_toplevels) {
        if (toplevel->Surface() == root)
            return toplevel.get();
    }
    return nullptr;
}

void Server::Focus(Toplevel* toplevel, bool reorder)
{
    if (toplevel) {
        if (!toplevel->IsMapped())
            return;
        // Activating a window from the taskbar brings it back from anywhere.
        if (toplevel->IsMinimized()) {
            toplevel->SetMinimized(false); // calls this function again
            return;
        }
        if (!toplevel->IsOnCurrentWorkspace())
            SwitchWorkspace(toplevel->Workspace());
        if (reorder) {
            std::erase(m_recent, toplevel);
            m_recent.insert(m_recent.begin(), toplevel);
        }
        toplevel->Raise();
    }

    if (m_focused != toplevel) {
        auto* previous = m_focused;
        m_focused = toplevel;
        if (previous)
            previous->SetActivated(false);
        if (toplevel)
            toplevel->SetActivated(true);
    }
    // A lock screen or launcher keeps the keyboard.
    if (m_focusedLayer && m_focusedLayer->TakesKeyboardExclusively())
        return;
    m_focusedLayer = nullptr;
    m_input->FocusKeyboard(toplevel ? toplevel->Surface() : nullptr);
}

void Server::FocusMostRecent()
{
    auto const it = std::find_if(m_recent.begin(), m_recent.end(), [](auto const* t) { return t->IsVisible(); });
    Focus(it == m_recent.end() ? nullptr : *it);
}

void Server::CycleFocus(int direction)
{
    std::vector<Toplevel*> candidates;
    for (auto* toplevel : m_recent) {
        if (toplevel->IsMapped() && toplevel->IsOnCurrentWorkspace())
            candidates.push_back(toplevel);
    }
    if (candidates.empty())
        return;
    m_cycling = true;
    int const count = int(candidates.size());
    auto const current = std::find(candidates.begin(), candidates.end(), m_focused);
    int const index = current == candidates.end() ? (direction > 0 ? -1 : 0) : int(current - candidates.begin());
    auto* next = candidates[std::size_t((index + direction + count) % count)];
    if (next->IsMinimized())
        next->SetMinimized(false);
    else
        Focus(next, false);
}

void Server::EndCycle()
{
    if (!m_cycling)
        return;
    m_cycling = false;
    if (m_focused)
        Focus(m_focused);
}

void Server::AddToplevel(std::unique_ptr<Toplevel> toplevel) { m_toplevels.push_back(std::move(toplevel)); }

void Server::RemoveToplevel(Toplevel* toplevel)
{
    m_input->Forget(toplevel);
    CloseMenu(); // its actions may refer to the window
    std::erase(m_recent, toplevel);
    if (m_focused == toplevel) {
        m_focused = nullptr;
        FocusMostRecent();
    }
    std::erase_if(m_toplevels, [&](auto const& other) { return other.get() == toplevel; });
}

void Server::ShowWindowMenu(Toplevel& toplevel, int x, int y)
{
    CloseMenu();
    auto const* output = OutputAt(x, y);
    if (!output)
        output = OutputUnderCursor();
    if (!output)
        return;

    auto* window = &toplevel;
    bool const maximized = toplevel.GetPlacement() == Toplevel::Placement::Maximized;
    std::vector<PopupMenu::Item> items;
    items.push_back({ "Minimize", [window] { window->SetMinimized(true); } });
    items.push_back({ maximized ? "Restore" : "Maximize", [window] { window->ToggleMaximized(); } });
    if (m_workspaceCount > 1) {
        items.push_back({});
        for (int i = 0; i < m_workspaceCount; ++i) {
            items.push_back({ "Move to Workspace " + std::to_string(i + 1), [window, i] { window->SetWorkspace(i); }, i != toplevel.Workspace() });
        }
    }
    items.push_back({});
    items.push_back({ "Close", [window] { window->Close(); } });
    m_menu = std::make_unique<PopupMenu>(LayerTree(Layer::Menu), std::move(items), x, y, output->Area(), *this);
    m_input->MenuOpened();
}

void Server::CloseMenu()
{
    if (!m_menu)
        return;
    m_menu.reset();
    if (m_input)
        m_input->MenuClosed();
}

// Layer surfaces

void Server::FocusLayer(LayerSurface* layer)
{
    if (m_focusedLayer && m_focusedLayer != layer && m_focusedLayer->TakesKeyboardExclusively())
        return;
    m_focusedLayer = layer;
    m_input->FocusKeyboard(layer->Handle()->surface);
}

void Server::LayerUnmapped(LayerSurface* layer)
{
    if (m_focusedLayer != layer)
        return;
    m_focusedLayer = nullptr;
    if (m_focused)
        Focus(m_focused);
    else
        FocusMostRecent();
}

void Server::PopupGrabEnded()
{
    // A panel's menu closed: the keyboard goes back to the window.
    if (m_focusedLayer && !m_focusedLayer->TakesKeyboardExclusively()) {
        m_focusedLayer = nullptr;
        m_input->FocusKeyboard(m_focused ? m_focused->Surface() : nullptr);
    }
}

void Server::RequestSystemMenu()
{
    // The menu belongs to a panel, and needs the keyboard.
    for (auto const& layer : m_layerSurfaces) {
        if (layer->Handle()->surface->mapped && layer->WantsKeyboard() && layer->Handle()->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
            FocusLayer(layer.get());
            m_shell->RequestSystemMenu();
            return;
        }
    }
}

void Server::RemoveLayerSurface(LayerSurface* layer)
{
    LayerUnmapped(layer);
    std::erase_if(m_layerSurfaces, [&](auto const& other) { return other.get() == layer; });
}

// Workspaces

void Server::SwitchWorkspace(int workspace)
{
    if (workspace < 0 || workspace >= m_workspaceCount || workspace == m_workspace)
        return;
    CloseMenu();
    m_workspace = workspace;
    for (auto const& toplevel : m_toplevels) {
        toplevel->UpdateVisibility();
        if (!toplevel->IsVisible())
            m_input->Forget(toplevel.get());
    }
    FocusMostRecent();
    m_shell->WorkspaceChanged();
    m_input->Refresh();
}

// The session's process

void Server::StartCommand()
{
    if (m_options.command.empty() || m_child > 0)
        return;
    if (m_startTimer)
        wl_event_source_timer_update(m_startTimer, 0);
    std::vector<char*> arguments;
    for (auto& argument : m_options.command)
        arguments.push_back(argument.data());
    arguments.push_back(nullptr);

    m_child = ::fork();
    if (m_child < 0) {
        wlr_log_errno(WLR_ERROR, "Could not start %s", arguments[0]);
        m_exitStatus = 1;
        Quit();
        return;
    }
    if (m_child == 0) {
        // The event loop blocked the signals that it handles.
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        ::signal(SIGPIPE, SIG_DFL);
        ::execvp(arguments[0], arguments.data());
        std::perror(arguments[0]);
        ::_exit(127);
    }
}

void Server::ChildExited()
{
    int status = 0;
    if (m_child <= 0 || ::waitpid(m_child, &status, WNOHANG) != m_child)
        return;
    m_child = -1;
    m_exitStatus = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    Quit();
}

}

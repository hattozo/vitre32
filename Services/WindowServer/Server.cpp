// SPDX-License-Identifier: BSD-2-Clause
#include "Server.h"

#include "Curtain.h"

#include "Input.h"
#include "LayerSurface.h"
#include "Monitors.h"
#include "Output.h"
#include "Popup.h"
#include "PopupEffects.h"
#include "PowerSaver.h"
#include "PopupMenu.h"
#include "SceneRenderer.h"
#include "SessionLock.h"
#include "Shadow.h"
#include "ShellProtocol.h"
#include "Toplevel.h"
#include "Flip.h"
#include "GlassSheet.h"
#include "WindowMotion.h"
#include "WindowSwitcher.h"
#include "Wireframe.h"
#include "XdgToplevel.h"
#include "Xwayland.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Language.h>
#include <LibVitreCore/Policy.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <utility>

namespace Vitre {

static constexpr int s_themePollInterval = 1000; // milliseconds
static constexpr int s_themeRareInterval = 60000;
static constexpr int s_themeSettles = 30; // one save causes several notifications

Server::Server(Options options)
    : m_options(std::move(options))
{
    LoadAppearance();
    LoadWorkspaces();
    m_monitors = std::make_unique<Monitors>(*this);
    m_monitors->Load(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
}

Server::~Server()
{
    if (!m_display)
        return;
    if (m_child > 0)
        ::kill(m_child, SIGTERM);
    m_xwayland.reset();
    if (m_xserver)
        wlr_xwayland_server_destroy(m_xserver);
    wl_display_destroy_clients(m_display);
    CloseMenu();
    m_switcher.reset();
    m_leavingSwitcher.reset();
    m_motions->Clear();
    m_peek->Clear();
    m_snap->Clear();
    for (auto* source : m_eventSources)
        wl_event_source_remove(source);
    m_effects.reset();
    m_motions.reset();
    m_peek.reset();
    m_snap.reset();
    m_wireframes.clear();
    m_lock.reset();
    m_shell.reset();
    m_input.reset();
    for (auto* listener : { &m_bell, &m_newOutput, &m_layoutChange, &m_newToplevel, &m_newPopup, &m_newLayerSurface, &m_newDecoration,
             &m_newLegacyDecoration, &m_requestActivate, &m_applyOutputs, &m_testOutputs, &m_captureToplevel, &m_newIdleInhibitor, &m_sessionActive })
        listener->Disconnect();
    // The backend destroys the outputs, which then remove themselves.
    if (m_backend)
        wlr_backend_destroy(m_backend);
    m_outputs.clear();
    if (m_scene)
        wlr_scene_node_destroy(&m_scene->tree.node);
    m_sceneRenderer.reset();
    if (m_allocator)
        wlr_allocator_destroy(m_allocator);
    if (m_renderer)
        wlr_renderer_destroy(m_renderer);
    // Whatever has a timer must be gone before the event loop, or it writes to memory
    // that others have by then. No sanitizer sees that, as libwayland does it.
    m_curtain.reset();
    m_power.reset();
    m_monitors.reset();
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
    if (m_options.hasXwayland) {
        wlr_xwayland_server_options options {};
        options.enable_wm = true;
        m_xserver = wlr_xwayland_server_create(m_display, &options);
    }
    // The signal must not get lost if the command ends at once.
    m_eventSources.push_back(wl_event_loop_add_signal(loop, SIGCHLD, [](int, void* data) {
        static_cast<Server*>(data)->ChildExited();
        return 0; }, this));
    // The desktop starts while the graphics card and Xwayland get ready, as the screen is
    // dark for as long as all of that takes. Whoever connects before that just waits.
    if (m_options.startsEarly || !m_xserver) {
        if (m_xserver && ::pipe2(m_ready, O_CLOEXEC) != 0)
            m_ready[0] = m_ready[1] = -1;
        if (m_options.startsEarly && ::pipe2(m_shown, O_CLOEXEC) != 0)
            m_shown[0] = m_shown[1] = -1;
        if (!StartCommand())
            return false;
        if (m_ready[0] >= 0)
            ::close(std::exchange(m_ready[0], -1));
        if (m_shown[0] >= 0)
            ::close(std::exchange(m_shown[0], -1));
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
    m_sceneRenderer = std::make_unique<SceneRenderer>(m_renderer, m_allocator);
    LoadGlass();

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
    // Polling needs no inotify or kqueue, and a stat() per second costs nothing.
    m_themeTimer = wl_event_loop_add_timer(loop, [](void* data) {
        auto* self = static_cast<Server*>(data);
        if (self->ThemeSignature() != self->m_themeSignature)
            self->ReloadTheme();
        self->WatchTheme();
        return 0; }, this);
    if (m_themeWatcher.Descriptor() >= 0)
        m_eventSources.push_back(wl_event_loop_add_fd(loop, m_themeWatcher.Descriptor(), WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
            auto* self = static_cast<Server*>(data);
            self->m_themeWatcher.Drain();
            wl_event_source_timer_update(self->m_themeTimer, s_themeSettles);
            return 0; }, this));
    WatchTheme();
    m_eventSources.push_back(m_themeTimer);

    m_effects = std::make_unique<PopupEffects>(*this);
    m_motions = std::make_unique<WindowMotions>(*this);
    m_peek = std::make_unique<Peek>(*this);
    m_snap = std::make_unique<SnapPreview>(*this);
    m_curtain = std::make_unique<Curtain>(*this);
    m_curtain->Begin();
    if (!m_curtain->IsBeginning())
        TellOfDesktop(false);
    m_effects->Load(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
    m_wireframeTimer = wl_event_loop_add_timer(loop, [](void* data) {
        static_cast<Server*>(data)->UpdateWireframes();
        return 0; }, this);
    m_eventSources.push_back(m_wireframeTimer);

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
    // Where the user is expected to look.
    if (auto const* main = m_monitors->Main()) {
        auto const area = main->Area();
        m_input->MovePointerTo(area.x + area.width / 2, area.y + area.height / 2);
    }
    if (m_xwayland) {
        m_startTimer = wl_event_loop_add_timer(loop, [](void* data) {
            static_cast<Server*>(data)->XwaylandReady();
            return 0; }, this);
        wl_event_source_timer_update(m_startTimer, 5000);
        m_eventSources.push_back(m_startTimer);
    } else if (m_xserver) {
        XwaylandReady(); // It never will be.
    }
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
    // Programs say when a picture of theirs is finished. With NVIDIA nothing else does, and
    // one that is only half drawn would be on the screen for a moment. An option of its own,
    // as a driver could get it wrong.
    if (int const card = wlr_renderer_get_drm_fd(m_renderer); card >= 0 && m_renderer->features.timeline && m_backend->features.timeline
        && !std::getenv("VITRE_NO_EXPLICIT_SYNC"))
        wlr_linux_drm_syncobj_manager_v1_create(m_display, 1, card);
    else
        wlr_log(WLR_INFO, "Programs can't say when their pictures are finished");
    wlr_screencopy_manager_v1_create(m_display);

    m_outputLayout = wlr_output_layout_create(m_display);
    wlr_xdg_output_manager_v1_create(m_display, m_outputLayout);
    m_scene = wlr_scene_create();
    m_sceneLayout = wlr_scene_attach_output_layout(m_scene, m_outputLayout);
    for (auto& layer : m_layers)
        layer = wlr_scene_tree_create(&m_scene->tree);

    m_newOutput.Connect(m_backend->events.new_output, [this](void* data) {
        m_outputs.push_back(std::make_unique<Output>(*this, static_cast<wlr_output*>(data)));
        m_monitors->Arrange();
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
    m_input->LoadSettings(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
    if (m_options.allowVirtualInput)
        m_input->EnableVirtualDevices();

    m_foreignToplevels = wlr_foreign_toplevel_manager_v1_create(m_display);
    CreateCaptureGlobals();
    auto* xdgShell = wlr_xdg_shell_create(m_display, 6);
    m_newToplevel.Connect(xdgShell->events.new_toplevel, [this](void* data) {
        AddToplevel(std::make_unique<XdgToplevel>(*this, static_cast<wlr_xdg_toplevel*>(data)));
    });
    m_newPopup.Connect(xdgShell->events.new_popup, [this](void* data) {
        // Without a parent it belongs to a layer surface, which will tell us.
        if (auto* popup = static_cast<wlr_xdg_popup*>(data); popup->parent)
            new Popup(*this, popup);
    });

    // Rung by Xwayland for programs in Wine, among others. Some do so for every
    // key that they don't like.
    m_bell.Connect(wlr_xdg_system_bell_v1_create(m_display, 1)->events.ring, [this](void*) {
        auto const now = std::chrono::steady_clock::now();
        if (now - std::exchange(m_lastBell, now) > std::chrono::milliseconds(250))
            Sound::Play("SystemDefault");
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
        auto* toplevel = ToplevelFor(event->surface);
        if (!toplevel || !toplevel->IsMapped())
            return;
        if (event->token->seat)
            Focus(toplevel);
        else
            toplevel->SetAttention(true);
    });

    m_lock = std::make_unique<SessionLock>(*this);
    m_idleNotifier = wlr_idle_notifier_v1_create(m_display);
    m_power = std::make_unique<PowerSaver>(*this);
    m_power->LoadSettings(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
    auto* inhibit = wlr_idle_inhibit_v1_create(m_display);
    m_newIdleInhibitor.Connect(inhibit->events.new_inhibitor, [this](void* data) {
        // A video plays, for example.
        auto* inhibitor = static_cast<wlr_idle_inhibitor_v1*>(data);
        auto* destroyed = new WlListener;
        m_idleInhibitors.push_back(inhibitor);
        destroyed->Connect(inhibitor->events.destroy, [this, inhibitor, destroyed](void*) {
            delete destroyed;
            std::erase(m_idleInhibitors, inhibitor);
            UpdateIdleInhibitors();
        });
        UpdateIdleInhibitors();
    });

    m_shell = std::make_unique<ShellProtocol>(*this);
    if (m_xserver)
        m_xwayland = Xwayland::Create(*this, compositor, m_xserver, [this] { XwaylandReady(); });
    // Another user comes to the screen, or this one comes back.
    if (m_session) {
        m_sessionActive.Connect(m_session->events.active, [this](void*) { m_session->active ? m_curtain->Return() : m_curtain->Leave(); });
    }
}

// Theme

static std::vector<std::filesystem::path> ThemeFiles() { return { XdgPaths::SettingsFile(), Theme::ActivePath(), Policy::FileOf(Policy::Scope::User), Policy::FileOf(Policy::Scope::Computer) }; }

void Server::WatchTheme()
{
    m_themeWatcher.Watch(ThemeFiles());
    // Rarely, if the kernel tells: it can't for disks of other computers.
    wl_event_source_timer_update(m_themeTimer, m_themeWatcher.Descriptor() >= 0 ? s_themeRareInterval : s_themePollInterval);
}

std::string Server::ThemeSignature() const
{
    std::string signature;
    for (auto const& path : ThemeFiles()) {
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

std::vector<wlr_box> Server::WindowAreas(wl_client const* without) const
{
    std::vector<wlr_box> areas;
    for (auto const layer : { Layer::OnTopOfFullscreen, Layer::Fullscreen, Layer::Top, Layer::WindowsOnTop, Layer::Windows, Layer::Bottom, Layer::Background }) {
        wlr_scene_node* node = nullptr;
        wl_list_for_each_reverse(node, &m_layers[std::size_t(layer)]->children, link)
        {
            if (!node->enabled || !node->data)
                continue;
            auto const* owner = static_cast<SceneOwner*>(node->data);
            if (auto const* toplevel = dynamic_cast<Toplevel const*>(owner)) {
                auto const* surface = toplevel->Surface();
                if (!surface || !toplevel->IsVisible() || wl_resource_get_client(surface->resource) == without)
                    continue;
                auto const box = toplevel->Geometry();
                auto const insets = toplevel->Insets();
                areas.push_back({ box.x - insets.left, box.y - insets.top, box.width + insets.left + insets.right, box.height + insets.top + insets.bottom });
            } else if (auto const* panel = dynamic_cast<LayerSurface const*>(owner)) {
                auto const* handle = panel->Handle();
                if (!handle->surface->mapped || wl_resource_get_client(handle->surface->resource) == without)
                    continue;
                int x = 0;
                int y = 0;
                wlr_scene_node_coords(node, &x, &y);
                areas.push_back({ x, y, int(handle->current.actual_width), int(handle->current.actual_height) });
            }
        }
    }
    return areas;
}

// For sharing the screen or a single window, see Services/Portal.
void Server::CreateCaptureGlobals()
{
    wlr_ext_image_copy_capture_manager_v1_create(m_display, 1);
    wlr_ext_output_image_capture_source_manager_v1_create(m_display, 1);
    m_capturableToplevels = wlr_ext_foreign_toplevel_list_v1_create(m_display, 1);
    auto* toplevels = wlr_ext_foreign_toplevel_image_capture_source_manager_v1_create(m_display, 1);
    m_captureToplevel.Connect(toplevels->events.new_request, [](void* data) {
        auto* request = static_cast<wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request*>(data);
        // The window is gone if there is no handle any more.
        if (!request->toplevel_handle)
            return;
        if (auto* source = static_cast<Toplevel*>(request->toplevel_handle->data)->CaptureSource())
            wlr_ext_foreign_toplevel_image_capture_source_manager_v1_request_accept(request, source);
    });
}

void Server::LoadAppearance()
{
    m_themeSignature = ThemeSignature();
    // Setup may just have imported others.
    if (auto const* cursors = std::getenv("XCURSOR_THEME"); m_input && cursors && XdgPaths::CursorTheme() != cursors) {
        XdgPaths::SetCursorEnvironment();
        m_input->ReloadCursorTheme();
    }
    // Keep the old theme if the new one can't be read.
    m_theme = Theme::LoadActive().value_or(m_theme);
    LoadGlass();
    m_titleText = std::make_unique<TextRenderer>(m_theme, true);
    m_menuText = std::make_unique<TextRenderer>(m_theme, false);
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_shadows = ShadowImages::Load();
    m_xpShadows = XdgPaths::IsSince("XP") ? ShadowImages::OfXp() : nullptr;
    // One switch for all, unless there is one for the kind. Windows 2000 has none.
    bool const shadows = settings.GetBool("Appearance", "Shadows").value_or(false);
    m_hasShadow[std::size_t(ShadowOf::Window)] = settings.GetBool("Appearance", "WindowShadows").value_or(shadows) || HasGlass(); // which always has one
    m_hasShadow[std::size_t(ShadowOf::Menu)] = settings.GetBool("Appearance", "MenuShadows").value_or(shadows || XdgPaths::IsSince("XP"));
    m_hasShadow[std::size_t(ShadowOf::Tooltip)] = settings.GetBool("Appearance", "TooltipShadows").value_or(shadows || XdgPaths::Edition() == "XP" || XdgPaths::IsSince("7")); // Windows Vista has none
    auto const geometry = settings.Get("Appearance", "ShowGeometry").value_or("");
    m_showGeometry = geometry == "OnMoveAndResize" ? ShowGeometry::MoveAndResize
        : geometry == "OnMoveOnly"                 ? ShowGeometry::Move
        : geometry == "OnResizeOnly"               ? ShowGeometry::Resize
                                                   : ShowGeometry::Never;
    m_animateWindows = settings.GetBool("Appearance", "AnimateWindows").value_or(true);
    m_snapsWindows = settings.GetBool("Appearance", "SnapWindows").value_or(XdgPaths::IsSince("7"));
    if (m_effects)
        m_effects->Load(settings);
    if (m_input)
        m_input->LoadSettings(settings);
    if (m_power)
        m_power->LoadSettings(settings);
}

// The appearance is loaded before there is a renderer.
bool Server::HasGlass() const { return m_theme.HasGlass() && m_sceneRenderer && m_sceneRenderer->CanDrawGlass(); }

void Server::LoadGlass()
{
    if (!HasGlass())
        return;
    auto const stripes = m_theme.GetSkin()->PictureOf("dwmwindow.reflections");
    m_sceneRenderer->SetStripes(stripes.width, stripes.height, stripes.pixels);
}

void Server::ReloadTheme()
{
    CloseMenu(); // it uses the old font
    m_switcher.reset();
    m_leavingSwitcher.reset();
    m_motions->Clear();
    m_peek->Clear();
    m_snap->Clear();
    LoadAppearance();
    LoadWorkspaces();
    m_monitors->Reload(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}));
    for (auto const& toplevel : m_toplevels)
        toplevel->RefreshFrame(true);
    for (auto const& output : m_outputs)
        output->Arrange();
    m_shell->Effects().ThemeChanged();
    m_shell->ThemeChanged();
}

void Server::LoadWorkspaces()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    int rows = 1;
    int columns = 1;
    // Before there were rows and columns, there was only a number.
    if (auto const count = settings.GetInt("Workspaces", "Count")) {
        rows = *count > 1 && *count % 2 == 0 ? 2 : 1;
        columns = *count / rows;
    }
    rows = std::clamp(settings.GetInt("Workspaces", "Rows").value_or(rows), 1, 16);
    columns = std::clamp(settings.GetInt("Workspaces", "Columns").value_or(columns), 1, 16);
    if (rows == m_workspaceRows && columns == m_workspaceColumns)
        return;
    m_workspaceRows = rows;
    m_workspaceColumns = columns;
    if (!m_shell)
        return;
    // Nothing may stay behind on a workspace that is gone.
    int const last = WorkspaceCount() - 1;
    for (auto const& toplevel : m_toplevels) {
        if (toplevel->Workspace() > last)
            toplevel->SetWorkspace(last);
    }
    if (m_workspace > last)
        SwitchWorkspace(last);
    m_shell->WorkspacesChanged();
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
    return m_monitors->Main();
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
    if (m_lock)
        m_lock->OutputRemoved(output->Handle());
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
    if (m_curtain)
        m_curtain->OutputsChanged();
    if (m_power)
        m_power->OutputsChanged();
    for (auto const& output : m_outputs) {
        output->Arrange();
        auto* head = wlr_output_configuration_head_v1_create(configuration, output->Handle());
        auto const area = output->Area();
        head->state.x = area.x;
        head->state.y = area.y;
        head->state.enabled = output->Handle()->enabled;
    }
    wlr_output_manager_v1_set_configuration(m_outputManager, configuration);
    if (m_shell)
        m_shell->OutputsChanged();
    if (m_xwayland)
        m_xwayland->UpdateWorkArea();
    if (m_lock)
        m_lock->OutputsChanged();
}

// A panel came, went or changed its size.
void Server::UsableAreaChanged()
{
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

void Server::Focus(Toplevel* toplevel)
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
        std::erase(m_recent, toplevel);
        m_recent.insert(m_recent.begin(), toplevel);
        m_isMenuInFront = false;
    }

    if (m_focused != toplevel) {
        m_peek->Hide();
        auto* previous = m_focused;
        m_focused = toplevel;
        if (previous)
            previous->SetActivated(false);
        if (toplevel)
            toplevel->SetActivated(true);
    }
    UpdateLayers();
    if (toplevel)
        toplevel->Raise();
    // A lock screen or launcher keeps the keyboard.
    if (m_focusedLayer && m_focusedLayer->TakesKeyboardExclusively())
        return;
    m_focusedLayer = nullptr;
    m_input->FocusKeyboard(toplevel ? toplevel->Surface() : nullptr);
}

bool Server::HasFullscreen() const
{
    return std::any_of(m_recent.begin(), m_recent.end(), [](auto const* window) { return window->IsVisible() && window->CoversEverything(); });
}

void Server::UpdateLayers()
{
    // From the back, as a window becomes the first one in its new layer.
    for (auto it = m_recent.rbegin(); it != m_recent.rend(); ++it)
        (*it)->UpdateLayer();
}

void Server::FocusMostRecent()
{
    auto const it = std::find_if(m_recent.begin(), m_recent.end(), [](auto const* t) { return t->IsVisible(); });
    Focus(it == m_recent.end() ? nullptr : *it);
}

void Server::RestoreKeyboardFocus()
{
    if (m_focusedLayer)
        m_input->FocusKeyboard(m_focusedLayer->Handle()->surface);
    else if (m_focused)
        m_input->FocusKeyboard(m_focused->Surface());
    else
        FocusMostRecent();
}

// Only what can be seen keeps the screens on: a browser that is minimized may have
// forgotten that it asked for it. And nobody watches anything on a locked screen.
void Server::UpdateIdleInhibitors()
{
    if (!m_power)
        return;
    auto const isSeen = [this](wlr_idle_inhibitor_v1 const* inhibitor) {
        if (!inhibitor->surface->mapped)
            return false;
        auto const* toplevel = ToplevelFor(wlr_surface_get_root_surface(inhibitor->surface));
        return !toplevel || toplevel->IsVisible();
    };
    bool const isInhibited = !(m_lock && m_lock->IsLocked()) && ((m_shell && m_shell->IsKeptAwake()) || std::ranges::any_of(m_idleInhibitors, isSeen));
    wlr_idle_notifier_v1_set_inhibited(m_idleNotifier, isInhibited);
    m_power->SetInhibited(isInhibited);
}

void Server::NotifyActivity()
{
    wlr_idle_notifier_v1_notify_activity(m_idleNotifier, m_input->Seat());
    m_power->NotifyActivity();
    // The picture moves with the pointer.
    if (m_sceneRenderer->Magnification() > 1)
        DamageScreens();
}

std::vector<Toplevel*> Server::WindowsToCycle() const
{
    std::vector<Toplevel*> windows;
    for (auto* toplevel : m_recent) {
        if (toplevel->IsMapped() && toplevel->IsOnCurrentWorkspace() && toplevel->IsInTaskbar())
            windows.push_back(toplevel);
    }
    return windows;
}

void Server::CycleFocus(int direction)
{
    if (!m_switcher) {
        auto windows = WindowsToCycle();
        auto const* output = OutputUnderCursor();
        if (windows.empty() || !output)
            return;
        // Without a focused window, the first one is already another.
        bool const skipsFirst = windows.front() == m_focused || direction < 0;
        m_leavingSwitcher.reset();
        if (HasGlass() && m_sceneRenderer->CanDrawPictures()) {
            windows.push_back(nullptr); // the desktop
            m_switcher = std::make_unique<Flip>(*this, std::move(windows), output->Area(), output->UsableArea());
        } else {
            m_switcher = std::make_unique<WindowSwitcher>(*this, std::move(windows), output->UsableArea());
        }
        if (skipsFirst)
            m_switcher->Move(direction);
        return;
    }
    m_switcher->Move(direction);
}

bool Server::CycleInSpace(int direction)
{
    if (m_switcher) {
        m_switcher->Move(direction);
        return true;
    }
    if (!HasGlass() || !m_sceneRenderer->CanDrawPictures())
        return false;
    auto windows = WindowsToCycle();
    auto const* output = OutputUnderCursor();
    if (windows.empty() || !output)
        return true;
    CloseMenu();
    m_leavingSwitcher.reset();
    windows.push_back(nullptr);
    m_switcher = std::make_unique<Flip3D>(*this, windows, output->Area(), output->UsableArea());
    return true;
}

std::uint32_t Server::CycleModifier() const { return m_switcher ? m_switcher->Modifier() : 0; }

bool Server::ChooseInCycle(double x, double y)
{
    if (!m_switcher)
        return false;
    bool const isTaken = m_switcher->TakesClicks();
    EndCycle(m_switcher->SelectAt(x, y));
    return isTaken;
}

void Server::AdvanceCycle()
{
    if (m_switcher)
        m_switcher->Advance();
    if (!m_leavingSwitcher)
        return;
    m_leavingSwitcher->Advance();
    if (m_leavingSwitcher->IsDone())
        m_leavingSwitcher.reset();
}

int Server::RecencyOf(Toplevel const& toplevel) const { return int(std::find(m_recent.begin(), m_recent.end(), &toplevel) - m_recent.begin()); }

void Server::EndCycle(bool accept)
{
    if (!m_switcher)
        return;
    // Kept for now, so that nobody sees the windows change behind it.
    auto switcher = std::move(m_switcher);
    m_motions->SetPaused(switcher->Modifier() == WLR_MODIFIER_LOGO);
    if (m_peek->IsShown()) {
        // One that comes back from the taskbar, and all that leave for the desktop, have motions of their own.
        auto const* selected = switcher->Selected();
        accept && !(selected && selected->IsVisible()) ? m_peek->Clear() : m_peek->Hide();
    }
    if (accept) {
        if (auto* selected = switcher->Selected()) {
            Focus(selected);
        } else if (std::any_of(m_recent.begin(), m_recent.end(), [](auto const* window) { return window->IsVisible() && window->IsInTaskbar(); })) {
            ToggleShowDesktop();
        }
    }
    m_motions->SetPaused(false);
    if (switcher->Leave())
        m_leavingSwitcher = std::move(switcher);
}

void Server::WindowGone(Toplevel* toplevel)
{
    m_peek->Forget(*toplevel);
    if (m_hanging == toplevel)
        m_hanging = nullptr;
    m_snap->Clear();
    std::erase(m_shakenOff, toplevel);
    if (m_switcher && !m_switcher->Remove(toplevel))
        m_switcher.reset();
    if (m_leavingSwitcher && !m_leavingSwitcher->Remove(toplevel))
        m_leavingSwitcher.reset();
}

void Server::ShowLayers(bool show)
{
    for (auto const layer : { Layer::Windows, Layer::WindowsOnTop, Layer::Top, Layer::Fullscreen, Layer::OnTopOfFullscreen, Layer::Overlay, Layer::Menu })
        wlr_scene_node_set_enabled(&m_layers[std::size_t(layer)]->node, show);
    for (auto const& output : m_outputs)
        output->Arrange();
    if (show)
        m_shell->Staying();
    else
        m_shell->LoggingOut();
}

void Server::SetEnding(Ending ending)
{
    auto const before = std::exchange(m_ending, ending);
    if (ending == Ending::Hidden && before != ending)
        ShowLayers(false);
    else if (ending == Ending::None && before != ending)
        ShowLayers(true);
    if (ending == Ending::None) {
        for (auto const& output : m_outputs)
            wlr_output_schedule_frame(output->Handle());
    }
}

void Server::LogOut()
{
    if (std::exchange(m_loggingOut, true))
        return;
    if (m_ending != Ending::None) { // the shell has seen to the rest
        Quit();
        return;
    }
    auto const wait = Sound::PlayAtEnd(Sound::FileFor("WindowsLogoff", Sound::CurrentScheme()) ? "WindowsLogoff" : "SystemExit"); // Windows 2000 has only one
    if (wait.count() == 0) {
        Quit();
        return;
    }
    ShowLayers(false);
    auto* timer = wl_event_loop_add_timer(wl_display_get_event_loop(m_display), [](void* data) {
        auto* server = static_cast<Server*>(data);
        server->GetCurtain().Close([server] { server->Quit(); });
        return 0; }, this);
    m_eventSources.push_back(timer);
    wl_event_source_timer_update(timer, int(wait.count()));
}

bool Server::AnimateWindow(wlr_box const& from, wlr_box const& to, std::string const& title, WindowIcons::Pixels const* icon)
{
    if (!m_animateWindows || HasGlass() || m_outputs.empty() || wlr_box_empty(&from) || wlr_box_empty(&to))
        return false;
    m_wireframes.push_back(std::make_unique<Wireframe>(*this, from, to, title, icon));
    if (m_wireframes.size() > 1)
        return true; // "Show Desktop" moves many at once
    ::clock_gettime(CLOCK_MONOTONIC, &m_wireframeStart);
    UpdateWireframes();
    return true;
}

void Server::DamageScreens()
{
    for (auto const& output : m_outputs) {
        if (auto* scene = wlr_scene_get_scene_output(m_scene, output->Handle()))
            SceneRenderer::AddDamage(*scene, { 0, 0, output->Handle()->width, output->Handle()->height });
        wlr_output_schedule_frame(output->Handle());
    }
}

void Server::UpdateWireframes()
{
    timespec now {};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    double const elapsed = double(now.tv_sec - m_wireframeStart.tv_sec) * 1000 + double(now.tv_nsec - m_wireframeStart.tv_nsec) / 1e6;
    std::erase_if(m_wireframes, [&](auto const& wireframe) { return !wireframe->Update(elapsed); });
    if (!m_wireframes.empty())
        wl_event_source_timer_update(m_wireframeTimer, 8);
    else
        for (auto* toplevel : std::vector(m_recent))
            toplevel->HasFlown();
}

void Server::ArrangeWindows(Arrangement arrangement)
{
    std::vector<Toplevel*> windows;
    for (auto* toplevel : m_recent) {
        if (toplevel->IsVisible() && toplevel->IsInTaskbar() && toplevel->CanMinimize() && toplevel->GetPlacement() != Toplevel::Placement::Fullscreen)
            windows.push_back(toplevel);
    }
    auto const* output = m_monitors->Main();
    if (windows.empty() || !output)
        return;
    auto const area = output->UsableArea();
    int const count = int(windows.size());
    if (arrangement == Arrangement::Cascade) {
        // The active window comes last, in front of the others.
        int const step = m_theme[MetricRole::CaptionHeight] + 1 + StylePainter::FrameWidth(m_theme, true);
        int const most = std::max(1, (area.height - area.height * 3 / 4) / step + 1);
        for (int i = 0; i < count; ++i) {
            auto* window = windows[std::size_t(count - 1 - i)];
            int const offset = i % most * step;
            window->PlaceFrame({ area.x + offset, area.y + offset, area.width * 3 / 4, area.height * 3 / 4 });
            window->Raise();
        }
        return;
    }
    // Windows above each other fill whole columns: 5 windows make 2 and 3.
    bool const sideBySide = arrangement == Arrangement::TileVertically;
    int lines = 1;
    while ((lines + 1) * (lines + 1) <= count)
        ++lines;
    if (count < 4)
        lines = 1;
    int next = 0;
    for (int line = 0; line < lines; ++line) {
        int const inLine = count / lines + (line >= lines - count % lines ? 1 : 0);
        for (int i = 0; i < inLine; ++i) {
            auto const part = [](int from, int size, int index, int parts) { return std::pair(from + size * index / parts, size * (index + 1) / parts - size * index / parts); };
            auto const [x, width] = sideBySide ? part(area.x, area.width, i, inLine) : part(area.x, area.width, line, lines);
            auto const [y, height] = sideBySide ? part(area.y, area.height, line, lines) : part(area.y, area.height, i, inLine);
            windows[std::size_t(next++)]->PlaceFrame({ x, y, width, height });
        }
    }
}

void Server::ToggleShowDesktop()
{
    std::vector<Toplevel*> visible;
    for (auto it = m_recent.rbegin(); it != m_recent.rend(); ++it) {
        if ((*it)->IsVisible() && (*it)->IsInTaskbar())
            visible.push_back(*it);
    }
    if (!visible.empty()) {
        m_hiddenForDesktop = visible;
        for (auto* toplevel : visible)
            toplevel->SetMinimized(true);
        return;
    }
    for (auto* toplevel : std::exchange(m_hiddenForDesktop, {})) {
        if (toplevel->IsMinimized() && toplevel->IsOnCurrentWorkspace())
            toplevel->SetMinimized(false);
    }
}

void Server::HideOthers(Toplevel& window)
{
    if (auto const hidden = std::exchange(m_shakenOff, {}); !hidden.empty()) {
        for (auto* other : hidden) {
            if (other->IsMinimized() && other->IsOnCurrentWorkspace())
                other->SetMinimized(false);
        }
        Focus(&window);
        return;
    }
    std::vector<Toplevel*> others;
    for (auto it = m_recent.rbegin(); it != m_recent.rend(); ++it) {
        if (*it != &window && (*it)->IsVisible() && (*it)->IsInTaskbar())
            others.push_back(*it);
    }
    for (auto* other : others)
        other->SetMinimized(true);
    m_shakenOff = std::move(others);
}

void Server::AddToplevel(std::unique_ptr<Toplevel> toplevel) { m_toplevels.push_back(std::move(toplevel)); }

void Server::RemoveToplevel(Toplevel* toplevel)
{
    WindowGone(toplevel);
    m_input->Forget(toplevel);
    m_shell->Effects().Forget(*toplevel);
    CloseMenu(); // its actions may refer to the window
    std::erase(m_recent, toplevel);
    std::erase(m_hiddenForDesktop, toplevel);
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
    // The same as the taskbar's.
    bool const canMove = toplevel.GetPlacement() == Toplevel::Placement::Floating;
    if (toplevel.CanMaximize())
        items.push_back({ Translated("Restore"), [window] { window->ToggleMaximized(); }, maximized, nullptr, {}, PixelGlyph::Restore });
    items.push_back({ Translated("Move"), [this, window] { m_input->MoveWithPointer(*window); }, canMove });
    if (toplevel.CanMinimize())
        items.push_back({ Translated("Minimize"), [window] { window->SetMinimized(true); }, true, nullptr, {}, PixelGlyph::Minimize });
    if (toplevel.CanMaximize())
        items.push_back({ Translated("Maximize"), [window] { window->ToggleMaximized(); }, !maximized, nullptr, {}, PixelGlyph::Maximize });
    items.push_back({});
    items.push_back({ Translated("Always on Top"), [window] { window->SetAlwaysOnTop(!window->IsAlwaysOnTop()); }, true, nullptr, toplevel.IsAlwaysOnTop() });
    if (WorkspaceCount() > 1) {
        items.push_back({});
        for (int i = 0; i < WorkspaceCount(); ++i) {
            items.push_back({ Translated("Move to Workspace") + " " + std::to_string(i + 1), [window, i] { window->SetWorkspace(i); }, i != toplevel.Workspace() });
        }
    }
    items.push_back({});
    items.push_back({ Translated("Close"), [window] { window->Close(); }, true, nullptr, {}, PixelGlyph::Close });
    m_menu = std::make_unique<PopupMenu>(LayerTree(Layer::Menu), std::move(items), x, y, output->Area(), *this);
    auto const& menu = m_menu->Box();
    m_effects->Appear(&m_menu->Tree()->node, &m_menu->Buffer()->node, { 0, 0, menu.width, menu.height }, { 1, 1 });
    m_input->MenuOpened();
}

void Server::CloseMenu(bool chosen)
{
    if (!m_menu)
        return;
    if (m_effects) {
        auto const item = chosen ? m_menu->SelectedItem() : Rect {};
        m_effects->Vanish(&m_menu->Tree()->node, { item.x, item.y, item.width, item.height });
    }
    m_menu.reset();
    if (m_input)
        m_input->MenuClosed();
}

// Layer surfaces

bool Server::HasPanel() const
{
    return std::ranges::any_of(m_layerSurfaces, [](auto const& layer) { return layer->Handle()->surface->mapped && layer->Handle()->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP; });
}

bool Server::HasExclusiveLayer() const { return m_focusedLayer && m_focusedLayer->TakesKeyboardExclusively(); }

void Server::FocusLayer(LayerSurface* layer)
{
    if (HasExclusiveLayer() && m_focusedLayer != layer && !(m_letsNextLayerFocus && layer->TakesKeyboardExclusively()))
        return;
    if (m_focusedLayer != layer && layer->TakesKeyboardExclusively())
        m_letsNextLayerFocus = false;
    m_focusedLayer = layer;
    m_input->FocusKeyboard(layer->Handle()->surface);
}

void Server::LayerUnmapped(LayerSurface* layer)
{
    if (m_focusedLayer != layer)
        return;
    m_focusedLayer = nullptr;
    // One that had it before, such as the question for a password
    for (auto const& other : m_layerSurfaces) {
        if (other.get() != layer && other->Handle()->surface->mapped && other->TakesKeyboardExclusively()) {
            FocusLayer(other.get());
            return;
        }
    }
    if (m_focused)
        Focus(m_focused);
    else
        FocusMostRecent();
}

void Server::SetMenuInFront(bool isInFront)
{
    if (std::exchange(m_isMenuInFront, isInFront) != isInFront)
        UpdateLayers();
}

void Server::PopupGrabEnded()
{
    SetMenuInFront(false);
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
            SetMenuInFront(true);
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
    if (workspace < 0 || workspace >= WorkspaceCount() || workspace == m_workspace)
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

void Server::SetMagnification(double by)
{
    if (m_sceneRenderer->Magnification() == by)
        return;
    m_sceneRenderer->SetMagnification(by);
    DamageScreens();
}

void Server::RunOwn(char const* program)
{
    // Its window would cover those that a test looks at.
    if (std::getenv("VITRE_TEST_NO_PROGRAMS"))
        return;
    std::error_code ec;
    auto directory = std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
    // Not every system has that, but the session is from the same directory.
    if (ec && !m_options.command.empty())
        directory = std::filesystem::path(m_options.command.front()).parent_path();
    auto const path = (directory / program).string();
    pid_t const child = ::fork();
    if (child < 0)
        return;
    if (child == 0) {
        // A grandchild, which nobody has to wait for.
        if (::fork() != 0)
            ::_exit(0);
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        ::signal(SIGPIPE, SIG_DFL);
        ::setsid();
        ::execl(path.c_str(), path.c_str(), nullptr);
        ::_exit(127);
    }
    while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR) { }
}

void Server::TellOfDesktop(bool playsStart)
{
    int const pipe = std::exchange(m_shown[1], -1);
    if (pipe < 0)
        return;
    // Nobody may be left to hear it.
    auto const before = ::signal(SIGPIPE, SIG_IGN);
    if (::write(pipe, playsStart ? "s" : "l", 1) != 1)
        wlr_log(WLR_INFO, "Nobody wants to know that the desktop is there");
    ::signal(SIGPIPE, before);
    ::close(pipe);
}

// Programs of X11 can start from now on, or if that takes suspiciously long.
void Server::XwaylandReady()
{
    if (m_startTimer)
        wl_event_source_timer_update(m_startTimer, 0);
    if (m_ready[1] >= 0)
        ::close(std::exchange(m_ready[1], -1));
    if (!m_options.startsEarly && !StartCommand()) {
        m_exitStatus = 1;
        Quit();
    }
}

bool Server::StartCommand()
{
    if (m_options.command.empty() || std::exchange(m_hasStarted, true))
        return true;
    std::vector<char*> arguments;
    for (auto& argument : m_options.command)
        arguments.push_back(argument.data());
    arguments.push_back(nullptr);

    m_child = ::fork();
    if (m_child < 0) {
        wlr_log_errno(WLR_ERROR, "Could not start %s", arguments[0]);
        return false;
    }
    if (m_child == 0) {
        // The event loop blocked the signals that it handles.
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        ::signal(SIGPIPE, SIG_DFL);
        ::setenv("WAYLAND_DISPLAY", m_options.socket.c_str(), 1);
        if (m_xserver)
            ::setenv("DISPLAY", m_xserver->display_name, 1);
        else
            ::unsetenv("DISPLAY"); // the one of a desktop around this one
        // SessionManager hears there when it may start the others.
        if (m_ready[0] >= 0) {
            ::fcntl(m_ready[0], F_SETFD, 0);
            ::setenv("VITRE_XWAYLAND_READY", std::to_string(m_ready[0]).c_str(), 1);
        }
        ::unsetenv("VITRE_DESKTOP_SHOWN");
        if (m_shown[0] >= 0) {
            ::fcntl(m_shown[0], F_SETFD, 0);
            ::setenv("VITRE_DESKTOP_SHOWN", std::to_string(m_shown[0]).c_str(), 1);
        }
        ::execvp(arguments[0], arguments.data());
        std::perror(arguments[0]);
        ::_exit(127);
    }
    return true;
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

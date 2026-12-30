// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TextRenderer.h"
#include "Shadow.h"
#include "MessageSounds.h"
#include "WindowIcons.h"
#include "Wlr.h"

#include <LibVitreCore/ChangeWatcher.h>
#include <LibVitreTheme/Theme.h>

#include <optional>

namespace Vitre {

class Input;
class LayerSurface;
class Monitors;
class Output;
class PowerSaver;
class PopupEffects;
class PopupMenu;
class SceneRenderer;
class SessionLock;
class Peek;
class ShellProtocol;
class SnapPreview;
class Toplevel;
class Switcher;
class WindowMotions;
class Wireframe;
class Xwayland;

// From back to front.
enum class Layer { Background, Bottom, Windows, WindowsOnTop, Top, Fullscreen, OnTopOfFullscreen, Overlay, Menu, DragIcon, Lock, Curtain, Count };

struct Options {
    std::string socket; // empty: choose a free name
    bool allowVirtualInput { false };
    bool hasXwayland { true };
    bool startsEarly { false }; // the command doesn't wait for Xwayland
    std::vector<std::string> command; // the session; the server ends with it
};

class Curtain;

class Server {
public:
    explicit Server(Options);
    ~Server();
    Server(Server const&) = delete;
    Server& operator=(Server const&) = delete;

    bool Start();
    int Run(); // the exit status for the process
    // Hides everything, and quits once the sound for this has been heard.
    void LogOut();
    enum class Ending { None, Hidden, Frozen }; // as in the protocol
    void SetEnding(Ending);
    Curtain& GetCurtain() { return *m_curtain; }
    bool IsEnding() const { return m_loggingOut || m_ending != Ending::None; }
    bool IsFrozen() const { return m_ending == Ending::Frozen; }
    void Quit()
    {
        m_ending = Ending::Frozen; // what programs leave behind as they end is not to be seen
        wl_display_terminate(m_display);
    }

    Theme const& CurrentTheme() const { return m_theme; }
    TextRenderer const& TitleText() const { return *m_titleText; }
    TextRenderer const& MenuText() const { return *m_menuText; }
    // Null if the user turned these shadows off.
    enum class ShadowOf { Window, Menu, Tooltip };
    // Windows XP gives them to the menus of all programs, but not to dropdowns.
    bool HasXpShadows() const { return m_xpShadows != nullptr; }
    ShadowImages const* Shadows(ShadowOf what) const { return !m_hasShadow[std::size_t(what)] ? nullptr : what != ShadowOf::Window && m_xpShadows ? m_xpShadows.get() : m_shadows.get(); }
    enum class ShowGeometry { Never, Move, Resize, MoveAndResize };
    ShowGeometry WhenToShowGeometry() const { return m_showGeometry; }
    MessageSounds& Messages() { return m_messages; }
    WindowIcons& Icons() { return m_icons; }
    void ReloadTheme();

    wl_display* Display() const { return m_display; }
    wlr_backend* Backend() const { return m_backend; }
    wlr_session* Session() const { return m_session; }
    wlr_renderer* Renderer() const { return m_renderer; }
    wlr_allocator* Allocator() const { return m_allocator; }
    SceneRenderer& GetSceneRenderer() const { return *m_sceneRenderer; }
    // Whether frames are made of glass now
    bool HasGlass() const;
    wlr_scene* Scene() const { return m_scene; }
    wlr_scene_tree* LayerTree(Layer layer) const { return m_layers[std::size_t(layer)]; }
    wlr_output_layout* OutputLayout() const { return m_outputLayout; }
    wlr_scene_output_layout* SceneLayout() const { return m_sceneLayout; }
    wlr_foreign_toplevel_manager_v1* ForeignToplevels() const { return m_foreignToplevels; }
    wlr_ext_foreign_toplevel_list_v1* CapturableToplevels() const { return m_capturableToplevels; }
    Input& GetInput() const { return *m_input; }
    SessionLock& Lock() const { return *m_lock; }
    void NotifyActivity(); // the user is there
    PowerSaver& Power() { return *m_power; }
    void UpdateIdleInhibitors(); // after anything that decides whether they count

    // Outputs
    std::vector<std::unique_ptr<Output>> const& Outputs() const { return m_outputs; }
    Output* OutputAt(double x, double y) const;
    Output* OutputUnderCursor() const;
    void RemoveOutput(Output*);
    void OutputsChanged();
    void UsableAreaChanged();
    void SetMagnification(double);
    void RunOwn(char const* program); // of the same directory
    // After anything that changes which windows are above the others.
    void UpdateLayers();
    bool HasFullscreen() const; // that covers everything now
    // While the start menu is open, it and the taskbar lie above programs in full screen.
    bool IsMenuInFront() const { return m_isMenuInFront; }
    void SetMenuInFront(bool);
    Monitors& GetMonitors() const { return *m_monitors; }

    // Windows
    std::vector<std::unique_ptr<Toplevel>> const& Toplevels() const { return m_toplevels; }
    Toplevel* ToplevelFor(wlr_surface*) const;
    // Of all windows and panels that can be seen, from the front, but those of this program
    std::vector<wlr_box> WindowAreas(wl_client const* without) const;
    Toplevel* FocusedToplevel() const { return m_focused; }
    // The one that the user is asked about, as its program hangs
    void SetHanging(Toplevel* toplevel) { m_hanging = toplevel; }
    Toplevel const* Hanging() const { return m_hanging; }
    // Null takes the focus away.
    void Focus(Toplevel*);
    void FocusMostRecent();
    void RestoreKeyboardFocus(); // after unlocking
    // Opens the window for Alt+Tab, or moves on in it.
    void CycleFocus(int direction);
    // The same in space. False if there is no glass for that.
    bool CycleInSpace(int direction);
    std::uint32_t CycleModifier() const; // which key ends it
    // The user clicked there. False if the click is for what lies below.
    bool ChooseInCycle(double x, double y);
    void AdvanceCycle(); // before each picture of the screen
    int RecencyOf(Toplevel const&) const; // 0 for the window that was used last
    bool IsCycling() const { return m_switcher != nullptr; }
    void EndCycle(bool accept);
    void WindowGone(Toplevel*); // it is about to unmap
    // Hides all windows of the workspace, or brings them back.
    void ToggleShowDesktop();
    enum class Arrangement { Cascade, TileHorizontally, TileVertically };
    void ArrangeWindows(Arrangement);
    // Shows a window going to its taskbar button, or coming back.
    // The titlebar flies from one place to the other. False if there is nothing
    // to see; else Toplevel::HasFlown() is called at the end.
    bool AnimateWindow(wlr_box const& from, wlr_box const& to, std::string const& title, WindowIcons::Pixels const* icon);
    bool AnimatesWindows() const { return m_animateWindows; }
    WindowMotions& Motions() const { return *m_motions; }
    Peek& GetPeek() const { return *m_peek; }
    SnapPreview& Snap() const { return *m_snap; }
    // Since Windows 7: windows take a half of the screen at its edges, and shaking
    // one hides the others.
    bool SnapsWindows() const { return m_snapsWindows; }
    void HideOthers(Toplevel&); // or brings them back
    void DamageScreens(); // everything is drawn anew
    void AddToplevel(std::unique_ptr<Toplevel>);
    void RemoveToplevel(Toplevel*);
    void ShowWindowMenu(Toplevel&, int x, int y);
    ShellProtocol& Shell() const { return *m_shell; }
    PopupMenu* Menu() const { return m_menu.get(); }
    void CloseMenu(bool chosen = false); // whether the user picked something
    PopupEffects& Effects() const { return *m_effects; }

    // Layer surfaces
    std::vector<std::unique_ptr<LayerSurface>> const& LayerSurfaces() const { return m_layerSurfaces; }
    // The screen of Ctrl+Alt+Del gets the keyboard even from one that keeps it.
    void LetNextLayerFocus() { m_letsNextLayerFocus = true; }
    bool HasExclusiveLayer() const;
    bool HasPanel() const; // such as the taskbar
    void FocusLayer(LayerSurface*);
    void LayerUnmapped(LayerSurface*);
    void PopupGrabEnded();
    void RequestSystemMenu();
    void RemoveLayerSurface(LayerSurface*);

    // Workspaces
    // Numbered row by row.
    int WorkspaceRows() const { return m_workspaceRows; }
    int WorkspaceColumns() const { return m_workspaceColumns; }
    int WorkspaceCount() const { return m_workspaceRows * m_workspaceColumns; }
    int CurrentWorkspace() const { return m_workspace; }
    void SwitchWorkspace(int);

private:
    std::vector<Toplevel*> WindowsToCycle() const;
    void ShowLayers(bool); // all but the background
    void CreateGlobals();
    void CreateCaptureGlobals();
    void ApplyOutputConfiguration(wlr_output_configuration_v1*, bool testOnly);
    void XwaylandReady();
public:
    // The desktop is about to be seen, for whoever plays a sound then: once
    void TellOfDesktop(bool playsStart);
private:
    bool StartCommand();
    void ChildExited();
    void ReplugOutputs();
    std::string ThemeSignature() const;
    void WatchTheme();
    void LoadAppearance();
    void LoadGlass();
    void LoadWorkspaces();
    void UpdateWireframes();

    Options m_options;
    Theme m_theme;
    std::unique_ptr<TextRenderer> m_titleText;
    std::unique_ptr<TextRenderer> m_menuText;
    std::unique_ptr<ShadowImages> m_shadows;
    std::unique_ptr<ShadowImages> m_xpShadows; // only there in Windows XP
    bool m_hasShadow[3] {};
    ShowGeometry m_showGeometry { ShowGeometry::Never };
    std::string m_themeSignature;
    WindowIcons m_icons;
    MessageSounds m_messages;

    wl_display* m_display { nullptr };
    wlr_session* m_session { nullptr };
    wlr_backend* m_backend { nullptr };
    wlr_renderer* m_renderer { nullptr };
    wlr_allocator* m_allocator { nullptr };
    std::unique_ptr<SceneRenderer> m_sceneRenderer;
    wlr_scene* m_scene { nullptr };
    wlr_scene_output_layout* m_sceneLayout { nullptr };
    wlr_scene_tree* m_layers[std::size_t(Layer::Count)] {};
    wlr_output_layout* m_outputLayout { nullptr };
    wlr_output_manager_v1* m_outputManager { nullptr };
    wlr_foreign_toplevel_manager_v1* m_foreignToplevels { nullptr };
    wlr_ext_foreign_toplevel_list_v1* m_capturableToplevels { nullptr };
    std::vector<wl_event_source*> m_eventSources;
    wl_event_source* m_themeTimer { nullptr };
    ChangeWatcher m_themeWatcher;
    bool m_loggingOut { false };
    Ending m_ending { Ending::None };
    wl_event_source* m_replugTimer { nullptr };
    wl_event_source* m_startTimer { nullptr };
    wlr_xwayland_server* m_xserver { nullptr };
    bool m_hasStarted { false }; // the command
    int m_shown[2] { -1, -1 };   // where TellOfDesktop() writes
    int m_ready[2] { -1, -1 };   // closed once programs of X11 can start

    std::unique_ptr<Monitors> m_monitors;
    std::unique_ptr<Curtain> m_curtain;
    std::vector<std::unique_ptr<Output>> m_outputs;
    std::vector<std::unique_ptr<Toplevel>> m_toplevels;
    std::vector<Toplevel*> m_recent; // most recently used first
    std::vector<std::unique_ptr<LayerSurface>> m_layerSurfaces;
    std::unique_ptr<Input> m_input;
    std::unique_ptr<ShellProtocol> m_shell;
    std::unique_ptr<SessionLock> m_lock;
    wlr_idle_notifier_v1* m_idleNotifier { nullptr };
    std::unique_ptr<PowerSaver> m_power;
    std::vector<wlr_idle_inhibitor_v1*> m_idleInhibitors;
    std::unique_ptr<Xwayland> m_xwayland;
    std::unique_ptr<PopupMenu> m_menu;
    Toplevel* m_focused { nullptr };
    Toplevel* m_hanging { nullptr };
    bool m_letsNextLayerFocus { false };
    LayerSurface* m_focusedLayer { nullptr };
    bool m_isMenuInFront { false };
    std::unique_ptr<Switcher> m_switcher;
    std::unique_ptr<Switcher> m_leavingSwitcher; // which still moves away
    bool m_animateWindows { true };
    std::vector<std::unique_ptr<Wireframe>> m_wireframes;
    std::unique_ptr<PopupEffects> m_effects;
    std::unique_ptr<WindowMotions> m_motions;
    std::unique_ptr<Peek> m_peek;
    std::unique_ptr<SnapPreview> m_snap;
    bool m_snapsWindows { false };
    std::vector<Toplevel*> m_shakenOff; // the topmost comes last
    wl_event_source* m_wireframeTimer { nullptr };
    timespec m_wireframeStart {};
    std::vector<Toplevel*> m_hiddenForDesktop; // the topmost comes last
    int m_workspaceRows { 1 }; // Windows has no more
    int m_workspaceColumns { 1 };
    int m_workspace { 0 };

    pid_t m_child { -1 };
    int m_exitStatus { 0 };

    WlListener m_bell;
    std::chrono::steady_clock::time_point m_lastBell {};
    WlListener m_newOutput;
    WlListener m_layoutChange;
    WlListener m_newToplevel;
    WlListener m_newPopup;
    WlListener m_newLayerSurface;
    WlListener m_newDecoration;
    WlListener m_newLegacyDecoration;
    WlListener m_requestActivate;
    WlListener m_applyOutputs;
    WlListener m_captureToplevel;
    WlListener m_testOutputs;
    WlListener m_newIdleInhibitor;
    WlListener m_sessionActive;
};

}

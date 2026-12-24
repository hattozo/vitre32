// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TextRenderer.h"
#include "Wlr.h"

#include <LibSereneTheme/Theme.h>

#include <optional>

namespace Serene {

class Input;
class LayerSurface;
class Output;
class PopupMenu;
class ShadowImages;
class ShellProtocol;
class Toplevel;
class Xwayland;

// From back to front.
enum class Layer { Background, Bottom, Windows, Top, Fullscreen, Overlay, Menu, DragIcon, Count };

struct Options {
    std::string socket; // empty: choose a free name
    bool allowVirtualInput { false };
    std::vector<std::string> command; // the session; the server ends with it
};

class Server {
public:
    explicit Server(Options);
    ~Server();
    Server(Server const&) = delete;
    Server& operator=(Server const&) = delete;

    bool Start();
    int Run(); // the exit status for the process
    void Quit() { wl_display_terminate(m_display); }

    Theme const& CurrentTheme() const { return m_theme; }
    TextRenderer const& TitleText() const { return *m_titleText; }
    TextRenderer const& MenuText() const { return *m_menuText; }
    // Null if the user turned shadows off.
    ShadowImages const* Shadows() const { return m_shadows.get(); }
    void ReloadTheme();

    wl_display* Display() const { return m_display; }
    wlr_backend* Backend() const { return m_backend; }
    wlr_session* Session() const { return m_session; }
    wlr_renderer* Renderer() const { return m_renderer; }
    wlr_allocator* Allocator() const { return m_allocator; }
    wlr_scene* Scene() const { return m_scene; }
    wlr_scene_tree* LayerTree(Layer layer) const { return m_layers[std::size_t(layer)]; }
    wlr_output_layout* OutputLayout() const { return m_outputLayout; }
    wlr_scene_output_layout* SceneLayout() const { return m_sceneLayout; }
    wlr_foreign_toplevel_manager_v1* ForeignToplevels() const { return m_foreignToplevels; }
    Input& GetInput() const { return *m_input; }

    // Outputs
    Output* OutputAt(double x, double y) const;
    Output* OutputUnderCursor() const;
    void RemoveOutput(Output*);
    void OutputsChanged();

    // Windows
    std::vector<std::unique_ptr<Toplevel>> const& Toplevels() const { return m_toplevels; }
    Toplevel* ToplevelFor(wlr_surface*) const;
    Toplevel* FocusedToplevel() const { return m_focused; }
    // Null takes the focus away. With `reorder` off the window does not become
    // the most recently used one, for Alt+Tab.
    void Focus(Toplevel*, bool reorder = true);
    void FocusMostRecent();
    void CycleFocus(int direction);
    void EndCycle();
    void AddToplevel(std::unique_ptr<Toplevel>);
    void RemoveToplevel(Toplevel*);
    void ShowWindowMenu(Toplevel&, int x, int y);
    PopupMenu* Menu() const { return m_menu.get(); }
    void CloseMenu();

    // Layer surfaces
    std::vector<std::unique_ptr<LayerSurface>> const& LayerSurfaces() const { return m_layerSurfaces; }
    void FocusLayer(LayerSurface*);
    void LayerUnmapped(LayerSurface*);
    void PopupGrabEnded();
    void RequestSystemMenu();
    void RemoveLayerSurface(LayerSurface*);

    // Workspaces
    int WorkspaceCount() const { return m_workspaceCount; }
    int CurrentWorkspace() const { return m_workspace; }
    void SwitchWorkspace(int);

private:
    void CreateGlobals();
    void ApplyOutputConfiguration(wlr_output_configuration_v1*, bool testOnly);
    void StartCommand();
    void ChildExited();
    void ReplugOutputs();
    std::string ThemeSignature() const;
    void LoadAppearance();

    Options m_options;
    Theme m_theme;
    std::unique_ptr<TextRenderer> m_titleText;
    std::unique_ptr<TextRenderer> m_menuText;
    std::unique_ptr<ShadowImages> m_shadows;
    std::string m_themeSignature;

    wl_display* m_display { nullptr };
    wlr_session* m_session { nullptr };
    wlr_backend* m_backend { nullptr };
    wlr_renderer* m_renderer { nullptr };
    wlr_allocator* m_allocator { nullptr };
    wlr_scene* m_scene { nullptr };
    wlr_scene_output_layout* m_sceneLayout { nullptr };
    wlr_scene_tree* m_layers[std::size_t(Layer::Count)] {};
    wlr_output_layout* m_outputLayout { nullptr };
    wlr_output_manager_v1* m_outputManager { nullptr };
    wlr_foreign_toplevel_manager_v1* m_foreignToplevels { nullptr };
    std::vector<wl_event_source*> m_eventSources;
    wl_event_source* m_themeTimer { nullptr };
    wl_event_source* m_replugTimer { nullptr };
    wl_event_source* m_startTimer { nullptr };

    std::vector<std::unique_ptr<Output>> m_outputs;
    std::vector<std::unique_ptr<Toplevel>> m_toplevels;
    std::vector<Toplevel*> m_recent; // most recently used first
    std::vector<std::unique_ptr<LayerSurface>> m_layerSurfaces;
    std::unique_ptr<Input> m_input;
    std::unique_ptr<ShellProtocol> m_shell;
    std::unique_ptr<Xwayland> m_xwayland;
    std::unique_ptr<PopupMenu> m_menu;
    Toplevel* m_focused { nullptr };
    LayerSurface* m_focusedLayer { nullptr };
    bool m_cycling { false };
    int m_workspaceCount { 4 };
    int m_workspace { 0 };

    pid_t m_child { -1 };
    int m_exitStatus { 0 };

    WlListener m_newOutput;
    WlListener m_layoutChange;
    WlListener m_newToplevel;
    WlListener m_newPopup;
    WlListener m_newLayerSurface;
    WlListener m_newDecoration;
    WlListener m_newLegacyDecoration;
    WlListener m_requestActivate;
    WlListener m_applyOutputs;
    WlListener m_testOutputs;
};

}

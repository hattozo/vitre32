// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Monitors.h"
#include "SurfaceEffects.h"

#include <map>

#include <algorithm>

namespace Vitre {

// Implements vitre_shell_v1.
class ShellProtocol {
public:
    void KeepAwake(wl_resource* by, bool);
    bool IsKeptAwake() const { return !m_awake.empty(); }
    bool IsBound(wl_resource* resource) const { return std::ranges::find(m_resources, resource) != m_resources.end(); }
    // The requests of a client
    void WatchMonitors(wl_resource*);
    void PrepareMonitor(wl_resource*, Monitors::Setup);
    void ApplyMonitors(wl_resource*, std::string const& main);

    explicit ShellProtocol(Server&);
    ~ShellProtocol();
    ShellProtocol(ShellProtocol const&) = delete;
    ShellProtocol& operator=(ShellProtocol const&) = delete;

    static bool IsOwnProgram(wl_client*, char const* except = nullptr); // of Vitre32

    void WorkspaceChanged();
    void ThemeChanged();
    void RequestSystemMenu();
    enum class Shortcut { Run, Explorer, Search, Security, PowerButton, SleepButton, LidClosed, LidOpened, Brighter, Darker, Microphone };
    void SendShortcut(Shortcut);
    void LoggingOut();
    void Staying();
    enum class VolumeKey : std::uint32_t { Up, Down, Mute };
    // False if nobody handles it.
    bool SendVolumeKey(VolumeKey);
    bool RequestLock();

    // Keys that programs hear of wherever the focus is. True if the windows
    // must not get it as well.
    bool KeyPressed(std::uint32_t code, std::uint32_t modifiers, std::uint32_t keysym, std::uint32_t time);
    void KeyReleased(std::uint32_t code, std::uint32_t time);
    void ReleaseGrabbedKeys();
    void GrabKey(wl_resource*, std::uint32_t id, std::uint32_t modifiers, std::uint32_t keysym);
    void UngrabKey(wl_resource*, std::uint32_t id);

    void ToplevelChanged(Toplevel const&);
    void IconChanged(Toplevel const&);
    void PlaceChanged(Toplevel const&);
    void AttentionChanged(Toplevel const&);
    bool AskAboutHanging(Toplevel const&); // false if nobody can
    void Kill(wl_resource*, wl_resource* handle); // the program of a window
    void SendToplevelState(wl_resource*, wl_resource* handle, Toplevel const&);
    Toplevel* ToplevelOf(wl_resource* handle) const; // null once it is gone
    enum class Screenshot : std::uint32_t { Desktop, Region, Window, Screen, RegionToClipboard };
    bool RequestScreenshot(Screenshot);
    void WorkspacesChanged(); // their number
    void OutputsChanged();

    SurfaceEffects& Effects() { return m_effects; }
    Server& GetServer() const { return m_server; }

    void Magnify(wl_resource* by, double factor); // until that program is gone

private:
    void Forget(wl_resource*);
    wl_resource* m_magnifier { nullptr };
    void SendWorkspaces(wl_resource*);
    void SendMonitors(wl_resource*);
    static void Bind(wl_client*, void* data, std::uint32_t version, std::uint32_t id);

    Server& m_server;
    SurfaceEffects m_effects;
    wl_global* m_global;
    std::vector<wl_resource*> m_awake; // those that want the screens to stay on
    std::vector<wl_resource*> m_resources;
    std::vector<wl_resource*> m_monitorWatchers;
    std::map<wl_resource*, std::vector<Monitors::Setup>> m_preparedMonitors;
    std::string m_mainOutput;
    struct KeyGrab {
        wl_resource* resource;
        std::uint32_t id;
        std::uint32_t modifiers;
        std::uint32_t keysym;
        std::uint32_t pressedCode { 0 }; // while it is down
    };
    std::vector<KeyGrab> m_keyGrabs;
};

}

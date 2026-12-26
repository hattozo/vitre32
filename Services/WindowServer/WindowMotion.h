// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Perspective.h"
#include "SceneRenderer.h"

#include <optional>

namespace Vitre {

class Server;
class Toplevel;

// Windows of glass tilt in space as they open, close, are minimized and so on, as
// in Windows Vista. A window that moves is hidden, and a picture of it takes its
// place, with frame, shadow and all; to the pointer and to programs it is where
// it will be. For Windows 2000 and XP, see Wireframe.
class WindowMotions {
public:
    explicit WindowMotions(Server&);
    ~WindowMotions();
    WindowMotions(WindowMotions const&) = delete;
    WindowMotions& operator=(WindowMotions const&) = delete;

    static double Slowness(); // 1, but for tests
    // Only with glass, and if the user wants animations
    bool ArePossible() const;
    void Open(Toplevel&); // it is there already
    void Close(Toplevel&); // its program has just hidden it
    // `button` is that in the taskbar. False if there is none.
    bool Minimize(Toplevel&, wlr_box const& button); // before it is hidden
    bool Restore(Toplevel&, wlr_box const& button); // after it is shown again
    // Other windows have come to the front. Those that close or are minimized stay
    // above them, if they were before.
    void ToFront(Toplevel const& former);
    // Also if another one asks for that later, as Wine does for the window of a dialog.
    void KeepInFront();
    // No picture may outlive its window, except of one that closes.
    void Forget(Toplevel const&);
    void Clear();
    // While Flip 3D takes the windows to their places itself
    void SetPaused(bool isPaused) { m_isPaused = isPaused; }

    // Before each picture of the screen
    void Advance();

private:
    enum class Kind { Open, Close, Minimize, Restore };
    struct Moving;
    double Forget(Toplevel const&, Kind before); // how far it was, from 0 to 1
    bool Start(Toplevel&, Kind, wlr_box const& from, wlr_box const& to, double progress = 0);
    // False at the end
    bool Show(Moving&, double progress);

    Server& m_server;
    std::vector<std::unique_ptr<Moving>> m_moving;
    bool m_isPaused { false };
    wl_event_source* m_timer; // in case that no screen wants pictures
};

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <LibVitreCore/WelcomePicture.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace Vitre {

class Server;

// In Windows Vista and later, one screen turns dark before the next one appears:
// the logon screen, the desktop, a locked screen and so on. Windows dims the lamp
// of the screen for that; here it is black over everything, which every graphics
// card can do.
class Curtain {
public:
    // How long that takes in milliseconds. An estimate, as only real screens show it.
    static constexpr int CloseTime = 400;
    static constexpr int OpenTime = 500;

    explicit Curtain(Server&);
    ~Curtain();
    Curtain(Curtain const&) = delete;
    Curtain& operator=(Curtain const&) = delete;

    bool IsWanted() const; // by the version of Windows and the user
    // A new session is dark until its desktop is there, or another window. After our login
    // screen, its last picture ("Welcome") stays for that long, and its ring goes on turning.
    void Begin();
    // A screen that is set up would be black until its first picture. With "Welcome" it
    // begins with that.
    void PaintFirst(wlr_output*, wlr_output_state&);
    // `then` comes once everything is dark, or at once without this effect.
    void Close(std::function<void()> then);
    // `atOnce` is for the login screen, which only fades in after the pearl.
    void Open(bool atOnce = false);
    bool IsBeginning() const { return m_isBeginning; }
    bool IsOpen() const { return m_goal == 0 && m_level == 0; }

    void OutputsChanged();

    // Another user is at the screen, and later this one again. Meanwhile, wlroots takes
    // all screens away, so the desktop, the taskbar and a locked screen are made anew:
    // that happens in the dark.
    void Leave();
    void Return();
    bool IsReturning() const { return m_isReturning; }

private:
    struct Greeting;
    void PlaceGreeting();
    void TurnRing();
    void EndGreeting();
    void Tick();
    bool IsReady() const;
    bool HasDesktop() const;
    void Show(double level);

    Server& m_server;
    wlr_scene_rect* m_black;
    wl_event_source* m_timer;
    double m_level { 0 };
    double m_goal { 0 };
    std::int64_t m_lastTick { 0 };
    std::int64_t m_begin { 0 };  // of the darkness
    std::int64_t m_until { 0 }; // when it opens by itself
    bool m_isBeginning { false };
    bool m_isReturning { false };
    bool m_hadDesktop { false };
    std::int64_t m_readySince { 0 };
    bool m_isDrawn { false };
    bool m_opensAtOnce { false };
    std::unique_ptr<Greeting> m_greeting;
    std::vector<std::function<void()>> m_then;
};

}

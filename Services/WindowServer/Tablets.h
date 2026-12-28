// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PenRings.h"
#include "Wlr.h"

#include <LibVitreCore/PenSettings.h>

#include <cmath>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace Vitre {

class Input;
class Server;
class Toplevel;

// Drawing tablets. A program that knows pens gets all that the pen tells, such as its
// pressure (tablet-v2, also through Xwayland). Everywhere else the pen is a mouse:
// its tip is the left button, and those on it the right and the middle one.
class Tablets {
public:
    Tablets(Server&, Input&);
    ~Tablets();
    Tablets(Tablets const&) = delete;
    Tablets& operator=(Tablets const&) = delete;

    void Load(ConfigFile const&); // [Tablet]
    void Add(wlr_input_device*); // a tablet, or the keys beside it

    // A pen is in a program that knows pens, which wants no pointer meanwhile.
    bool IsInProgram() const { return Active() != nullptr; }
    bool OwnsCursor(wlr_seat_client const*) const;
    // Whether the pen is down in a window or a program, which may then ask for it to be
    // moved, or for something to be dragged. HandOver() makes the pen a mouse for that.
    bool IsDownIn(Toplevel const&) const;
    bool IsDownIn(wlr_seat_client const*) const;
    void HandOver(bool holdsButton);

    // Whether the pointer is the star of Windows Vista now, as a pen is a mouse
    bool HasCursor() const;
    void DrawCursor() const;

    void MouseMoved(); // the pointer belongs to the mouse again
    void Cancel();
    void KeyboardFocusChanged(wlr_surface*);

private:
    struct Tablet {
        wlr_input_device* device;
        wlr_tablet_v2_tablet* tablet;
        WlListener destroy;
    };
    // What a hand does is measured on the tablet: a pixel is a tenth of a millimeter with some
    // and a thirtieth with others.
    struct Hand {
        double x { 0 };
        double y { 0 };
        double To(Hand const& other) const { return std::hypot(other.x - x, other.y - y); }
    };
    struct Tool {
        wlr_tablet_tool* tool;
        wlr_tablet_v2_tablet_tool* forPrograms;
        bool isInProgram { false };
        bool isDown { false };           // there
        std::set<std::uint32_t> buttons; // held there
        // What each button of the pen that is held does
        std::map<std::uint32_t, PenSettings::Button> held;
        bool isScrolling { false };
        double scrolled { 0 };
        // Where it is on the tablet, 0 to 1 and in millimeters
        double x { 0 };
        double y { 0 };
        Hand hand;
        bool isNew { true }; // it has just come near
        // The last tap, for the next one to be a double click: where the hand was, and where
        // the pointer
        std::uint32_t tapTime { 0 };
        Hand tap;
        double tapX { 0 };
        double tapY { 0 };
        int taps { 0 };
        // While a button is held, the pointer only leaves its place once the hand really
        // moves, and catches up with the pen little by little.
        Hand grip;
        double gripX { 0 };
        double gripY { 0 };
        bool isGripped { false };
        double behindX { 0 }; // how far it was behind, and since when
        double behindY { 0 };
        std::uint32_t behindSince { 0 };
        double penX { 0 }; // where the pen is on the screens
        double penY { 0 };
        double toldX { 0 }; // where the pointer should be by now
        double toldY { 0 };
        std::set<std::uint32_t> asMouse; // buttons of the mouse that it holds
        // Where the corner of the surface is
        double originX { 0 };
        double originY { 0 };
        double pressure { 0 };
        double tiltX { 0 };
        double tiltY { 0 };
        WlListener setCursor;
        WlListener destroy;
    };
    struct Pad {
        wlr_tablet_pad* pad;
        wlr_tablet_v2_tablet_pad* forPrograms;
        wlr_surface* entered { nullptr };
        unsigned int mode { 0 };
        WlListener button;
        WlListener ring;
        WlListener strip;
        WlListener destroy;
    };

    Tool* Active() const;
    Tool& Find(wlr_tablet_tool*);
    Tablet* Find(wlr_tablet const*) const;
    Tablet* TabletOf(Pad const&) const;
    void AddPad(wlr_input_device*);
    wlr_box ReachOf(wlr_tablet const&) const; // on the screens
    // Where the pen is in the layout. False if the tablet counts as a mouse.
    bool Place(Tool&, wlr_tablet_tool_axis_event const&, double& x, double& y) const;
    void Act(Tool&, std::uint32_t button, bool down, std::uint32_t time);
    void Scroll(Tool&, double by, std::uint32_t time);
    bool IsEraser(Tool const& tool) const { return tool.tool->type == WLR_TABLET_TOOL_TYPE_ERASER; }
    void ShowCursor(bool isNear, Tool const&);
    void Tapped(Tool&, std::uint32_t time);
    void Grip(Tool&, double x, double y, Hand const& from);
    void Steady(Tool&, double& x, double& y, std::uint32_t time);
    void LetGo(Tool&, std::uint32_t time);
    // Whether a program can do something with a pen, by what kind of program it is
    bool IsForPens(wlr_surface*) const;

    // Since Windows Vista, a tap waits for what becomes of it: a click, a click of the
    // right button if it is held for long, a flick, or dragging.
    void BeginToWait(Tool&, std::uint32_t time);
    bool GoesOnWaiting(std::uint32_t time);
    void StopWaiting(std::uint32_t button); // an ordinary click, or the beginning of dragging
    void ReleaseWaiting(Tool&, std::uint32_t time);
    int FlickDirection(std::uint32_t time) const; // or -1
    void Do(PenSettings::Flick);
    // A flick scrolls smoothly, as in the programs of Windows Vista that did it well.
    void Glide(double by);
    bool KeepGliding(); // whether there is more to do
    void StopGliding() { m_glide = {}; }
    struct Gliding {
        wlr_surface* surface { nullptr }; // null if nothing glides; only compared
        std::uint32_t started { 0 };
        double all { 0 };
        double done { 0 };
        int steps { 0 }; // of a wheel, in parts of 120
    } m_glide;
    struct Waiting {
        Tool* tool { nullptr };
        std::uint32_t time { 0 };
        double x { 0 }; // of the pointer
        double y { 0 };
        Hand from;
        Hand last;
        double path { 0 };         // how far the hand went
        std::uint32_t moved { 0 }; // when it left its place, or 0
        std::uint32_t fast { 0 };  // when it last was as quick as for a flick
        std::deque<std::pair<std::uint32_t, Hand>> recent;
        bool canFlick { false };
        bool isRight { false }; // held for long enough
        bool isLate { false };  // too late for the beginning of a flick
    } m_waiting;
    mutable std::map<std::string, bool> m_forPens; // by app id
    wl_event_source* m_holdTimer;
    wl_event_source* m_glideTimer;

    void Moved(wlr_tablet_tool_axis_event const&);
    void Near(wlr_tablet_tool_proximity_event const&);
    void Tip(wlr_tablet_tool_tip_event const&);
    void Button(wlr_tablet_tool_button_event const&);
    // The surface that gets the pen itself, or null
    wlr_surface* ProgramAt(Tablet const&, Tool const&, double x, double y, double& surfaceX, double& surfaceY) const;
    void Enter(Tool&, Tablet const&, wlr_surface*, double surfaceX, double surfaceY);
    void TellPressure(Tool const&) const;
    void PressedIn(Tool const&) const;
    void Leave(Tool&);
    void MouseButton(Tool&, std::uint32_t button, bool down, std::uint32_t time);

    Server& m_server;
    Input& m_input;
    PenSettings m_pen;
    PenRings m_rings;
    Tool* m_near { nullptr }; // whose pointer is shown
    wlr_tablet_manager_v2* m_manager;
    // Programs of X11 look for pens when they start and never again, and Xwayland has none
    // before the first tablet. Drivers such as OpenTabletDriver bring that later, so there
    // is always one that nobody can touch.
    wlr_tablet m_placeholder {};
    std::vector<std::unique_ptr<Tablet>> m_tablets;
    std::vector<std::unique_ptr<Tool>> m_tools;
    std::vector<std::unique_ptr<Pad>> m_pads;
    WlListener m_axis;
    WlListener m_proximity;
    WlListener m_tip;
    WlListener m_button;
};

}

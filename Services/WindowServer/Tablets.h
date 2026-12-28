// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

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

    void Add(wlr_input_device*); // a tablet, or the keys beside it

    // A pen is in a program that knows pens, which wants no pointer meanwhile.
    bool IsInProgram() const { return Active() != nullptr; }
    bool OwnsCursor(wlr_seat_client const*) const;
    // Whether the pen is down in a window or a program, which may then ask for it to be
    // moved, or for something to be dragged. HandOver() makes the pen a mouse for that.
    bool IsDownIn(Toplevel const&) const;
    bool IsDownIn(wlr_seat_client const*) const;
    void HandOver(bool holdsButton);

    void MouseMoved(); // the pointer belongs to the mouse again
    void Cancel();
    void KeyboardFocusChanged(wlr_surface*);

private:
    struct Tablet {
        wlr_input_device* device;
        wlr_tablet_v2_tablet* tablet;
        WlListener destroy;
    };
    struct Tool {
        wlr_tablet_tool* tool;
        wlr_tablet_v2_tablet_tool* forPrograms;
        bool isInProgram { false };
        bool isDown { false };           // there
        std::set<std::uint32_t> buttons; // held there
        std::set<std::uint32_t> asMouse; // buttons of the mouse that it holds
        // Where the corner of the surface is
        double originX { 0 };
        double originY { 0 };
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
    void Map(wlr_input_device*) const;

    void Moved(wlr_tablet_tool_axis_event const&);
    void Near(wlr_tablet_tool_proximity_event const&);
    void Tip(wlr_tablet_tool_tip_event const&);
    void Button(wlr_tablet_tool_button_event const&);
    // The surface that gets the pen itself, or null
    wlr_surface* ProgramAt(Tablet const&, Tool const&, double x, double y, double& surfaceX, double& surfaceY) const;
    void PressedIn(Tool const&) const;
    void Leave(Tool&);
    void MouseButton(Tool&, std::uint32_t button, bool down, std::uint32_t time);

    Server& m_server;
    Input& m_input;
    wlr_tablet_manager_v2* m_manager;
    std::vector<std::unique_ptr<Tablet>> m_tablets;
    std::vector<std::unique_ptr<Tool>> m_tools;
    std::vector<std::unique_ptr<Pad>> m_pads;
    WlListener m_axis;
    WlListener m_proximity;
    WlListener m_tip;
    WlListener m_button;
};

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Wlr.h"

#include <functional>
#include <string>

namespace Vitre {

// A made-up tablet for the tests, as no protocol has one. It does what a pipe in $XDG_RUNTIME_DIR says, a
// word and numbers in each line: "in", "out", "move X Y PRESSURE" (on 1280x720),
// "tip 1", "wait MILLISECONDS", "size WIDTH HEIGHT" (in millimeters),
// "live" (from then on, all happens when it is said), "button CODE 1" and "key NUMBER 1" (0 for letting go),
// "unplug" and "plug" (one whose name begins with "late" isn't there at first), and "nameless" (a pen without a number: wlroots makes a new one of it
// each time that it comes near, as with OpenTabletDriver and most tablets but Wacom's).
class TestTablet {
public:
    TestTablet(wl_event_loop*, char const* name, std::function<void(wlr_input_device*)> const& add);
    ~TestTablet();
    TestTablet(TestTablet const&) = delete;
    TestTablet& operator=(TestTablet const&) = delete;

private:
    void Read();
    void Do(std::string const& line);
    void Plug();
    void ForgetTool();

    int m_file { -1 };
    wl_event_source* m_source { nullptr };
    std::string m_text;
    std::uint32_t m_time { 1000 };
    bool m_isLive { false };
    bool m_isNameless { false };
    bool m_isPlugged { false };
    std::function<void(wlr_input_device*)> m_add;
    double m_x { 0 };
    double m_y { 0 };
    wlr_tablet m_tablet {};
    wlr_tablet_tool m_tool {};
    wlr_tablet_pad m_pad {};
};

}

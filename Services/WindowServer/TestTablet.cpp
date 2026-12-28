// SPDX-License-Identifier: BSD-2-Clause
#include "TestTablet.h"

#include <cstdlib>
#include <fcntl.h>
#include <sstream>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace Vitre {

TestTablet::TestTablet(wl_event_loop* loop, char const* name, std::function<void(wlr_input_device*)> const& add)
{
    if (auto const* directory = std::getenv("XDG_RUNTIME_DIR")) {
        auto const path = std::string(directory) + '/' + name;
        ::mkfifo(path.c_str(), 0600);
        m_file = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    }
    static constexpr wlr_tablet_pad_impl pad { .name = "test" };
    m_add = add;
    m_tool.type = WLR_TABLET_TOOL_TYPE_PEN;
    m_tool.pressure = true;
    wl_signal_init(&m_tool.events.destroy);
    wlr_tablet_pad_init(&m_pad, &pad, "Test keys");
    m_pad.button_count = 4;
    if (!std::string_view(name).starts_with("late"))
        Plug();
    add(&m_pad.base);
    if (m_file >= 0)
        m_source = wl_event_loop_add_fd(loop, m_file, WL_EVENT_READABLE, [](int, std::uint32_t, void* data) {
            static_cast<TestTablet*>(data)->Read();
            return 0; }, this);
}

TestTablet::~TestTablet()
{
    if (m_source)
        wl_event_source_remove(m_source);
    if (m_file >= 0)
        ::close(m_file);
    wlr_tablet_pad_finish(&m_pad);
    wl_signal_emit_mutable(&m_tool.events.destroy, &m_tool);
    if (m_isPlugged)
        wlr_tablet_finish(&m_tablet);
}

void TestTablet::Plug()
{
    static constexpr wlr_tablet_impl tablet { .name = "test" };
    if (std::exchange(m_isPlugged, true))
        return;
    m_tablet = {};
    wlr_tablet_init(&m_tablet, &tablet, "Test tablet");
    m_add(&m_tablet.base);
}

// As wlroots does with pens that have no number, each time they leave the tablet
void TestTablet::ForgetTool()
{
    wl_signal_emit_mutable(&m_tool.events.destroy, &m_tool);
    wl_signal_init(&m_tool.events.destroy);
}

void TestTablet::Read()
{
    char buffer[256];
    for (ssize_t n = 0; (n = ::read(m_file, buffer, sizeof(buffer))) > 0;)
        m_text.append(buffer, std::size_t(n));
    for (std::size_t end = 0; (end = m_text.find('\n')) != std::string::npos;) {
        auto const line = m_text.substr(0, end);
        m_text.erase(0, end + 1);
        Do(line);
    }
}

void TestTablet::Do(std::string const& line)
{
    std::istringstream in(line);
    std::string word;
    double a = 0;
    double b = 0;
    double c = 0;
    in >> word >> a >> b >> c;
    if (!m_isPlugged && word != "plug")
        return;
    if (m_isLive) {
        timespec now {};
        clock_gettime(CLOCK_MONOTONIC, &now);
        m_time = std::uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000);
    } else {
        m_time += 10;
    }
    if (word == "in" || word == "out") {
        wlr_tablet_tool_proximity_event event { .tablet = &m_tablet, .tool = &m_tool, .time_msec = m_time, .x = 0, .y = 0, .state = word == "in" ? WLR_TABLET_TOOL_PROXIMITY_IN : WLR_TABLET_TOOL_PROXIMITY_OUT };
        wl_signal_emit_mutable(&m_tablet.events.proximity, &event);
        if (word == "out" && m_isNameless)
            ForgetTool();
    } else if (word == "nameless") {
        m_isNameless = true;
    } else if (word == "plug") {
        Plug();
    } else if (word == "unplug" && std::exchange(m_isPlugged, false)) {
        ForgetTool();
        wlr_tablet_finish(&m_tablet);
    } else if (word == "move") {
        wlr_tablet_tool_axis_event event {};
        event.tablet = &m_tablet;
        event.tool = &m_tool;
        event.time_msec = m_time;
        event.updated_axes = WLR_TABLET_TOOL_AXIS_X | WLR_TABLET_TOOL_AXIS_Y | WLR_TABLET_TOOL_AXIS_PRESSURE;
        event.x = a / 1280;
        event.y = b / 720;
        event.dx = a - m_x;
        event.dy = b - m_y;
        m_x = a;
        m_y = b;
        event.pressure = c;
        wl_signal_emit_mutable(&m_tablet.events.axis, &event);
    } else if (word == "wait") {
        m_time += std::uint32_t(a); // only for the times of what follows
    } else if (word == "size") {
        m_tablet.width_mm = a;
        m_tablet.height_mm = b;
    } else if (word == "live") {
        m_isLive = true;
    } else if (word == "tip") {
        wlr_tablet_tool_tip_event event { .tablet = &m_tablet, .tool = &m_tool, .time_msec = m_time, .x = 0, .y = 0, .state = a != 0 ? WLR_TABLET_TOOL_TIP_DOWN : WLR_TABLET_TOOL_TIP_UP };
        wl_signal_emit_mutable(&m_tablet.events.tip, &event);
    } else if (word == "button") {
        wlr_tablet_tool_button_event event { .tablet = &m_tablet, .tool = &m_tool, .time_msec = m_time, .button = std::uint32_t(a), .state = b != 0 ? WLR_BUTTON_PRESSED : WLR_BUTTON_RELEASED };
        wl_signal_emit_mutable(&m_tablet.events.button, &event);
    } else if (word == "key") {
        wlr_tablet_pad_button_event event { .time_msec = m_time, .button = std::uint32_t(a), .state = b != 0 ? WLR_BUTTON_PRESSED : WLR_BUTTON_RELEASED, .mode = 0, .group = 0 };
        wl_signal_emit_mutable(&m_pad.events.button, &event);
    }
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "Keys.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace Vitre::Recovery {

template<std::size_t Bits>
static bool HasBit(unsigned long const (&bits)[Bits], unsigned bit)
{
    return bits[bit / (8 * sizeof(long))] >> (bit % (8 * sizeof(long))) & 1;
}

Keys::~Keys()
{
    for (auto const& [name, device] : m_devices)
        ::close(device.file);
}

void Keys::Look()
{
    auto* directory = ::opendir("/dev/input");
    if (!directory)
        return;
    while (auto const* entry = ::readdir(directory)) {
        std::string const name = entry->d_name;
        if (!name.starts_with("event") || m_devices.contains(name))
            continue;
        Device device;
        device.file = ::open(("/dev/input/" + name).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (device.file < 0)
            continue;
        unsigned long absolute[ABS_CNT / (8 * sizeof(long)) + 1] {}, keys[KEY_CNT / (8 * sizeof(long)) + 1] {}, properties[1] {};
        ::ioctl(device.file, EVIOCGBIT(EV_ABS, sizeof absolute), absolute);
        ::ioctl(device.file, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        ::ioctl(device.file, EVIOCGPROP(sizeof properties), properties);
        if (HasBit(absolute, ABS_X) && HasBit(absolute, ABS_Y)) {
            for (int axis : { 0, 1 }) {
                input_absinfo info {};
                if (::ioctl(device.file, EVIOCGABS(axis == 0 ? ABS_X : ABS_Y), &info) == 0) {
                    device.least[axis] = info.minimum;
                    device.most[axis] = info.maximum;
                }
            }
            // A touchscreen or the mouse of a virtual machine tells a place on the screen.
            device.isPad = HasBit(keys, BTN_TOOL_FINGER) && !HasBit(properties, INPUT_PROP_DIRECT);
        }
        m_devices.emplace(name, device);
    }
    ::closedir(directory);
}

std::vector<pollfd> Keys::Sources() const
{
    std::vector<pollfd> sources;
    for (auto const& [name, device] : m_devices)
        sources.push_back({ device.file, POLLIN, 0 });
    return sources;
}

bool Keys::WasPressed(int code)
{
    bool const was = std::ranges::find(m_pressed, code) != m_pressed.end();
    m_pressed.clear();
    return was;
}

static Event KeyEvent(int code, bool isShift)
{
    using Key = Event::Key;
    Event event { Event::Kind::Key };
    switch (code) {
    case KEY_TAB:
        event.key = isShift ? Key::BackTab : Key::Tab;
        return event;
    case KEY_ENTER:
    case KEY_KPENTER:
        event.key = Key::Enter;
        return event;
    case KEY_SPACE:
        event.key = Key::Space;
        return event;
    case KEY_ESC:
        event.key = Key::Escape;
        return event;
    case KEY_UP:
    case KEY_LEFT:
        event.key = Key::Up;
        return event;
    case KEY_DOWN:
    case KEY_RIGHT:
        event.key = Key::Down;
        return event;
    case KEY_PAGEUP:
        event.key = Key::PageUp;
        return event;
    case KEY_PAGEDOWN:
        event.key = Key::PageDown;
        return event;
    case KEY_HOME:
        event.key = Key::Home;
        return event;
    case KEY_END:
        event.key = Key::End;
        return event;
    }
    for (auto const& [first, letters] : { std::pair { KEY_Q, "qwertyuiop" }, { KEY_A, "asdfghjkl" }, { KEY_Z, "zxcvbnm" } }) {
        if (code >= first && code < first + int(std::char_traits<char>::length(letters))) {
            event.key = Key::Letter;
            event.letter = letters[code - first];
            return event;
        }
    }
    return event;
}

void Keys::Read(Device& device, std::vector<Event>& events)
{
    input_event raw[64];
    double dx = 0, dy = 0;
    auto const flush = [&] {
        if (dx != 0 || dy != 0)
            events.push_back({ Event::Kind::Move, Event::Key::None, 0, dx, dy });
        dx = dy = 0;
        if (device.hasMoved && device.x >= 0 && device.y >= 0)
            events.push_back({ Event::Kind::Put, Event::Key::None, 0, device.x, device.y });
        device.hasMoved = false;
    };
    for (;;) {
        auto const length = ::read(device.file, raw, sizeof raw);
        if (length < ssize_t(sizeof raw[0]))
            break;
        for (std::size_t i = 0; i < std::size_t(length) / sizeof raw[0]; ++i) {
            auto const& event = raw[i];
            if (event.type == EV_SYN && event.code == SYN_REPORT) {
                flush();
            } else if (event.type == EV_REL && event.code == REL_X) {
                dx += event.value;
            } else if (event.type == EV_REL && event.code == REL_Y) {
                dy += event.value;
            } else if (event.type == EV_REL && event.code == REL_WHEEL) {
                events.push_back({ Event::Kind::Wheel, Event::Key::None, 0, 0, -3.0 * event.value });
            } else if (event.type == EV_ABS && (event.code == ABS_X || event.code == ABS_Y)) {
                int const axis = event.code == ABS_Y;
                int const range = std::max(1, device.most[axis] - device.least[axis]);
                if (!device.isPad) {
                    (axis ? device.y : device.x) = double(event.value - device.least[axis]) / range;
                    device.hasMoved = true;
                    continue;
                }
                if (device.last[axis]) {
                    // The width of the pad goes over some 1200 points.
                    double const by = (event.value - *device.last[axis]) * 1200.0 / std::max(1, device.most[0] - device.least[0]);
                    (axis ? dy : dx) += by;
                    device.moved += std::abs(by);
                }
                device.last[axis] = event.value;
            } else if (event.type == EV_KEY) {
                if (event.code == KEY_LEFTSHIFT || event.code == KEY_RIGHTSHIFT) {
                    m_isShift = event.value != 0;
                } else if (event.code == BTN_LEFT || (event.code == BTN_TOUCH && !device.isPad)) {
                    flush();
                    events.push_back({ event.value ? Event::Kind::Press : Event::Kind::Release });
                } else if (event.code == BTN_TOUCH) {
                    // A short touch is a click.
                    long const now = event.input_event_sec * 1000 + event.input_event_usec / 1000;
                    if (event.value) {
                        device.touchedAt = now;
                        device.moved = 0;
                    } else if (now - device.touchedAt < 200 && device.moved < 12) {
                        events.push_back({ Event::Kind::Press });
                        events.push_back({ Event::Kind::Release });
                    }
                    device.last[0].reset(), device.last[1].reset();
                } else if (event.value != 0) {
                    if (event.value == 1)
                        m_pressed.push_back(event.code);
                    if (auto const key = KeyEvent(event.code, m_isShift); key.key != Event::Key::None)
                        events.push_back(key);
                }
            }
        }
    }
    flush();
}

std::vector<Event> Keys::Read()
{
    std::vector<Event> events;
    std::erase_if(m_devices, [&](auto& one) {
        Read(one.second, events);
        pollfd source { one.second.file, POLLIN, 0 };
        if (::poll(&source, 1, 0) <= 0 || !(source.revents & (POLLERR | POLLHUP | POLLNVAL)))
            return false;
        ::close(one.second.file);
        return true;
    });
    return events;
}

}

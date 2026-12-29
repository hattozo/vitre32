// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Desk.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

struct pollfd;

namespace Vitre::Recovery {

// All keyboards, mice and touchpads, as the kernel has them. Letters are those of an
// American keyboard, which is enough for what they choose.
class Keys {
public:
    ~Keys();
    // Asks for new ones from time to time.
    void Look();
    std::vector<pollfd> Sources() const;
    std::vector<Event> Read();
    bool WasPressed(int code); // since the last call, such as KEY_F8

private:
    struct Device {
        int file { -1 };
        bool isPad { false }; // whose places only count from one to the next
        int least[2] {};
        int most[2] {};
        std::optional<int> last[2];
        bool isTouched { false };
        double moved { 0 }; // since the finger came down, for taps
        long touchedAt { 0 };
        double x { -1 };
        double y { -1 };
        bool hasMoved { false };
    };
    void Read(Device&, std::vector<Event>&);

    std::map<std::string, Device> m_devices;
    std::vector<int> m_pressed;
    bool m_isShift { false };
};

}

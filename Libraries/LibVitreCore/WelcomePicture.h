// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Vitre {

// The last picture of the login screen ("Welcome"), which the session goes on with until its
// desktop is there. The login screen is another program of another user, and has to end
// before the session can have the screen.
struct WelcomePicture {
    std::string output; // the screen, such as "DP-2"
    int width { 0 };
    int height { 0 };
    std::vector<std::uint32_t> pixels; // without the ring
    // The ring that turns: its pictures lie below each other. There may be none.
    int ringX { 0 };
    int ringY { 0 };
    int ringSize { 0 };
    int ringCount { 0 };
    std::vector<std::uint32_t> ring;
    // The computer has started and logged on by itself: the session plays the sound of the
    // start, in place of that of the logon.
    bool playsStart { false };
    std::int64_t age { 0 }; // in milliseconds, once it was loaded

    // Of the ring, now. Both programs have the same one at the same time.
    static int Frame(int count);

    // Where the login screen leaves it
    static std::filesystem::path File();
    bool Save(std::filesystem::path const&) const;
    // Nothing unless it was made a moment ago, by somebody else
    static std::optional<WelcomePicture> Load(std::filesystem::path const&, bool alsoOwn = false);
};

}

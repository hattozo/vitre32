// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Image.h"

#include <string>
#include <vector>

namespace Vitre::Import {

// A figure of Microsoft Agent, such as the dog of the Search Companion: a file with
// the ending .acs, whose format is described on the web.
struct Character {
    struct Branch {
        int frame;
        int percent;
    };
    struct Frame {
        int image { -1 }; // or nothing to be seen
        int milliseconds { 0 };
        int sound { -1 };
        int exit { -1 }; // where to go on to come to an end
        std::vector<Branch> branches;
    };
    struct Motion {
        std::string name;
        std::vector<Frame> frames;
    };

    std::string name;
    std::string description;
    int width { 0 };
    int height { 0 };
    std::vector<Motion> motions;
    std::vector<Image> images; // each of them once, already put together
    std::vector<Bytes> sounds; // WAV files, as long as the data is there
};

// Both throw Error.
Character ReadCharacter(Bytes);
// The way its pictures are packed. `size` is what comes out.
std::vector<std::uint8_t> UnpackCharacterData(Bytes, std::size_t size);

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The sounds of the desktop. A sound scheme, a file in SoundSchemes/, says
// which file belongs to which event. The names of the events are those that
// Windows has for them, such as SystemHand for a critical stop.
namespace Vitre::Sound {

inline constexpr char const* DefaultScheme = "Windows Default";

// The scheme that the settings name.
std::string CurrentScheme();
std::vector<std::string> Schemes();
// Nothing if the event has no sound.
std::optional<std::filesystem::path> FileFor(std::string_view event, std::string const& scheme);
// A scheme names files in Sounds/ without their directory.
std::optional<std::filesystem::path> Find(std::string const& file);

// How loud they are next to other programs, from 0 to 100: [Sounds] Volume.
int VolumePercent();

void Play(std::string_view event);
// For the start of a session, when the sound card may not be there yet: waits for it for up
// to 20 seconds, in the background.
void PlayAtStart(std::string_view event);
// The same, but not before a letter comes from `signal`, which it leaves open: "l" for
// `event`, or "s" for the sound of the start if there is one. If nothing comes, the session
// has ended before its desktop was there.
void PlayAtSignal(std::string_view event, int signal);
// What the login screen plays as the computer starts. Since Windows Vista, it is a part of
// Windows that nobody can change, and not among the events. Older imports have it there.
std::optional<std::filesystem::path> StartFile();
// Also says how long it takes, for those who must wait: none if there is
// nothing to hear, and never more than six seconds.
std::chrono::milliseconds PlayAtEnd(std::string_view event);
std::chrono::milliseconds LengthOf(std::filesystem::path const&); // of a WAV file
void PlayFile(std::filesystem::path const&);

}

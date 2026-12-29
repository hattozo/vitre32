// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

namespace Vitre::Backup {

// Where backups go: a folder on a drive, which is known by its UUID, as it may be plugged in
// somewhere else the next time, or any folder, such as one of the network.
struct Location {
    std::string uuid;
    std::filesystem::path folder; // on that drive, or the whole path without one
    std::string name; // as the user knows it

    bool IsSet() const { return !uuid.empty() || !folder.empty(); }
    // Empty if the drive is not mounted
    std::filesystem::path Root() const;
    // The one that a path is on
    static Location Of(std::filesystem::path const&);
    bool operator==(Location const&) const = default;
};

struct Schedule {
    enum class Often { Off, Daily, Weekly, Monthly };
    Often often { Often::Weekly };
    int day { 0 };   // 0 to 6 from Sunday on, or that of the month
    int hour { 19 };

    bool operator==(Schedule const&) const = default;
    // For OnCalendar of systemd
    std::string Calendar() const;
    // After `now`, or 0
    std::time_t Next(std::time_t now) const;
};

// What the user has set up: ~/.config/Vitre32/Backup.ini
struct Plan {
    Location location;
    std::vector<std::filesystem::path> items; // empty for what is chosen by default
    bool hasImage { false };                  // whether a system image is part of it
    bool keepsOneImage { false };
    Schedule schedule;
    bool isPaused { false }; // the schedule, which stays as it was

    bool IsSet() const { return location.IsSet(); }
    bool operator==(Plan const&) const = default;
    static std::filesystem::path File();
    static Plan Load();
    bool Save() const;

    // What will be saved: the items, or all of the user's own files without those that
    // programs can make again
    std::vector<std::filesystem::path> Folders() const;
    // Whether the walk leaves this out
    bool IsLeftOut(std::filesystem::path const&) const;
};

// What came of the last one: ~/.local/state/Vitre32/Backup.ini
struct Outcome {
    enum class Result { None, Good, Skipped, Cancelled, Failed }; // Skipped: but for some files
    Result result { Result::None };
    std::time_t time { 0 };
    std::string error;

    static Outcome Load();
    void Save() const;
};

}

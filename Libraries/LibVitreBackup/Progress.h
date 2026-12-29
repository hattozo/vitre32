// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace Vitre::Backup {

// The backup that runs now, for all who want to show it: $XDG_RUNTIME_DIR/vitre32-backup.ini
struct Progress {
    int process { 0 };
    std::string what; // a text of ours, or a path
    int percent { 0 };

    static std::filesystem::path File();
    // Nothing if none runs
    static std::optional<Progress> Load();
    void Save() const;
    static void Clear();
    // Asks it to stop. It then ends by itself.
    static bool Stop();
};

// Held by the one that runs, as there may only be one. Empty if there is another.
class OnlyOneRun {
public:
    OnlyOneRun();
    ~OnlyOneRun();
    OnlyOneRun(OnlyOneRun const&) = delete;
    OnlyOneRun& operator=(OnlyOneRun const&) = delete;
    explicit operator bool() const { return m_fd >= 0; }

private:
    int m_fd { -1 };
};

}

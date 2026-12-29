// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Store.h"

#include <atomic>
#include <functional>

namespace Vitre::Backup {

// What the one who starts it hears and can do. All of it is called in the same thread.
struct Watcher {
    std::function<void(std::string const& what, std::uint64_t done, std::uint64_t all)> progress; // in bytes
    std::atomic<bool> const* isCancelled { nullptr };

    bool Stops() const { return isCancelled && *isCancelled; }
    void Tell(std::string const& what, std::uint64_t done, std::uint64_t all) const
    {
        if (progress)
            progress(what, done, all);
    }
};

// Saves what is new since the last time. Files that can't be read are left out, and the
// outcome says so. If there is no space left, the oldest set goes. It does not keep the outcome.
Outcome Run(Plan const&, Watcher const& = {});

// Whether what that needs is there, or why it is not
std::string MissingProgram();

struct Conflict {
    std::filesystem::path path; // that is there already
    Version saved;
};
enum class Decision { Replace, Skip, KeepBoth, Cancel };

struct RestoreRequest {
    std::vector<std::string> paths; // files or whole folders, as they are in the catalog
    int upTo { -1 };                // for the version of that backup
    std::filesystem::path folder;   // where to; empty for where they were
    bool keepsFolders { true };     // all of the folders above them, within `folder`
};
struct Restored {
    int files { 0 };
    std::vector<std::string> problems;
    std::string error; // why it could not go on
    bool isCancelled { false };
};
Restored Restore(Store const&, RestoreRequest const&, std::function<Decision(Conflict const&)> const& decide, Watcher const& = {});

// "Name (2).txt", which is free
std::filesystem::path FreeName(std::filesystem::path const&);

}

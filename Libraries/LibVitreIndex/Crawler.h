// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "FileTree.h"

#include <atomic>
#include <functional>
#include <set>
#include <unordered_map>

namespace Vitre::Index {

// Keeps the tree as the disks are. The first time it reads all directories; from then on
// it asks each one only when it was changed, which takes a fraction of a second for a
// whole computer. For the folders of the user, the kernel tells at once.
class Crawler {
public:
    // Without roots, all of the computer, but nothing that is no disk (/proc), or far
    // away (a server).
    Crawler(FileTree&, std::vector<std::string> roots);
    ~Crawler();
    Crawler(Crawler const&) = delete;
    Crawler& operator=(Crawler const&) = delete;

    // Whether anything is different. Stops early once `isCancelled` is set.
    bool Refresh(std::atomic<bool> const& isCancelled);
    // Where the user has files: the home folder, and disks beside that of the system
    std::vector<std::string> UserRoots() const;

    // Lets the kernel tell of changes in these folders, and those in them that aren't
    // hidden. It has to be called again for new ones.
    void Watch(std::string const& folder);
    int WatchDescriptor() const { return m_notify; } // -1 if this system can't
    // What it told. Whether anything is different.
    bool ReadChanges();

private:
    struct Place {
        std::string path;
        Id id;
    };
    bool Read(std::vector<Place>, std::atomic<bool> const& isCancelled);
    void FindMounts();
    bool IsLeftOut(std::string const& path) const { return m_leftOut.contains(path); }

    FileTree& m_tree;
    std::vector<std::string> m_roots;
    std::set<std::string> m_leftOut; // mounted there, but not to be read
    std::vector<std::string> m_disks;
    int m_notify { -1 };
    std::unordered_map<int, std::string> m_watched;
    std::unordered_map<std::string, int> m_watches;
};

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Vitre {

// Lets the kernel tell when one of some files may be different, also if it is replaced or
// comes only later. It saves processors from waking up only to look.
class ChangeWatcher {
public:
    ChangeWatcher();
    ~ChangeWatcher();
    ChangeWatcher(ChangeWatcher const&) = delete;
    ChangeWatcher& operator=(ChangeWatcher const&) = delete;

    // Can be read when there is something, or is -1 where the system can't do that
    int Descriptor() const { return m_descriptor; }
    // These, and no others any more
    void Watch(std::vector<std::filesystem::path> const& files);
    // Forgets what it told. The caller then looks itself.
    void Drain();

private:
    int m_descriptor { -1 };
    std::map<std::string, int> m_watches; // of directories
};

}

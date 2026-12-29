// SPDX-License-Identifier: BSD-2-Clause
#include "ChangeWatcher.h"

#ifdef __linux__
#    include <sys/inotify.h>
#    include <unistd.h>
#endif

#include <set>

namespace Vitre {

namespace fs = std::filesystem;

#ifdef __linux__

ChangeWatcher::ChangeWatcher()
    : m_descriptor(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC))
{
}

ChangeWatcher::~ChangeWatcher()
{
    if (m_descriptor >= 0)
        ::close(m_descriptor);
}

void ChangeWatcher::Watch(std::vector<fs::path> const& files)
{
    if (m_descriptor < 0)
        return;
    std::set<std::string> wanted;
    std::error_code ec;
    for (auto const& file : files) {
        if (file.empty())
            continue;
        // Its directory, as saving replaces the file; or the nearest one that is there.
        auto directory = file.parent_path();
        while (!fs::exists(directory, ec) && directory.has_relative_path())
            directory = directory.parent_path();
        wanted.insert(directory.string());
        // It may only be a link.
        if (auto const real = fs::canonical(file, ec); !ec)
            wanted.insert(real.parent_path().string());
    }
    for (auto it = m_watches.begin(); it != m_watches.end();) {
        if (wanted.contains(it->first)) {
            ++it;
            continue;
        }
        ::inotify_rm_watch(m_descriptor, it->second);
        it = m_watches.erase(it);
    }
    for (auto const& directory : wanted) {
        // Also those that are there, as it may be another directory of that name by now
        int const watch = ::inotify_add_watch(m_descriptor, directory.c_str(), IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR);
        if (watch >= 0)
            m_watches[directory] = watch;
    }
}

void ChangeWatcher::Drain()
{
    alignas(inotify_event) char data[4096];
    while (m_descriptor >= 0 && ::read(m_descriptor, data, sizeof data) > 0) {
    }
}

#else

ChangeWatcher::ChangeWatcher() = default;
ChangeWatcher::~ChangeWatcher() = default;
void ChangeWatcher::Watch(std::vector<fs::path> const&) { }
void ChangeWatcher::Drain() { }

#endif

}

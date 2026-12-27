// SPDX-License-Identifier: BSD-2-Clause
#include "Crawler.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <sstream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#ifdef __linux__
#    include <sys/inotify.h>
#endif

namespace Vitre::Index {

static constexpr std::size_t s_mostWatched = 16384; // of the 65536 and more that a user may have

static std::int64_t TimeOf(struct stat const& info)
{
#ifdef __NetBSD__
    auto const& time = info.st_mtimespec;
#else
    auto const& time = info.st_mtim;
#endif
    return std::int64_t(time.tv_sec) * 1000000000 + time.tv_nsec;
}

Crawler::Crawler(FileTree& tree, std::vector<std::string> roots)
    : m_tree(tree)
    , m_roots(std::move(roots))
{
#ifdef __linux__
    m_notify = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
#endif
    if (m_roots.empty())
        FindMounts(); // so that UserRoots() knows them from the start
}

Crawler::~Crawler()
{
    if (m_notify >= 0)
        ::close(m_notify);
}

// The kernel writes spaces and the like as \040.
[[maybe_unused]] static std::string Unescaped(std::string const& text)
{
    std::string plain;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 3 < text.size()) {
            plain += char((text[i + 1] - '0') * 64 + (text[i + 2] - '0') * 8 + (text[i + 3] - '0'));
            i += 3;
        } else {
            plain += text[i];
        }
    }
    return plain;
}

void Crawler::FindMounts()
{
    m_leftOut.clear();
    m_disks.clear();
#ifdef __linux__
    std::ifstream file("/proc/self/mountinfo");
    std::set<std::string> seen;
    for (std::string line; std::getline(file, line);) {
        // 36 35 98:0 /mnt1 /mnt2 rw,noatime master:1 - ext3 /dev/root rw,errors=continue
        std::istringstream words(line);
        std::string id, parent, device, root, place, word, type, source;
        words >> id >> parent >> device >> root >> place;
        while (words >> word && word != "-") {
        }
        words >> type >> source;
        place = Unescaped(place);
        if (place == "/") {
            seen.insert(type == "btrfs" ? source + root : device);
            continue;
        }
        bool const isDisk = source.starts_with("/dev/") || type == "zfs" || type == "bcachefs" || type == "btrfs" || (type == "tmpfs" && place == "/tmp");
        // The same disk at a second place would show all of its files twice.
        if (!isDisk || type.starts_with("squashfs") || !seen.insert(type == "btrfs" ? source + root : device).second)
            m_leftOut.insert(place);
        else if (type != "tmpfs" && place != "/boot" && !place.starts_with("/boot/") && place != "/efi" && place != "/usr" && place != "/var" && !place.starts_with("/var/") && place != "/home")
            m_disks.push_back(place);
    }
#else
    for (auto const* place : { "/dev", "/proc", "/kern", "/sys", "/compat/linux/proc", "/compat/linux/sys" })
        m_leftOut.insert(place);
#endif
}

std::vector<std::string> Crawler::UserRoots() const
{
    auto roots = m_disks;
    if (auto const* home = std::getenv("HOME"); home && *home == '/')
        roots.emplace_back(home);
    return roots;
}

static bool ReadDirectory(std::string const& path, std::vector<FileTree::Item>& items, std::int64_t& modified)
{
    int const descriptor = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0)
        return false;
    // Before reading, so that what changes meanwhile is found the next time.
    struct stat info {};
    if (::fstat(descriptor, &info) == 0)
        modified = TimeOf(info);
    auto* directory = ::fdopendir(descriptor);
    if (!directory) {
        ::close(descriptor);
        return false;
    }
    while (auto const* entry = ::readdir(directory)) {
        std::string_view const name = entry->d_name;
        if (name == "." || name == "..")
            continue;
        struct stat about {};
        FileTree::Item item { std::string(name) };
        if (::fstatat(descriptor, entry->d_name, &about, AT_SYMLINK_NOFOLLOW) == 0) {
            item.isDirectory = S_ISDIR(about.st_mode);
            item.size = S_ISREG(about.st_mode) && about.st_size > 0 ? std::uint64_t(about.st_size) : 0;
            item.modified = std::int64_t(about.st_mtime);
        }
        items.push_back(std::move(item));
    }
    ::closedir(directory);
    return true;
}

bool Crawler::Read(std::vector<Place> places, std::atomic<bool> const& isCancelled)
{
    std::mutex mutex;
    std::condition_variable isMore;
    std::deque<Place> waiting(std::make_move_iterator(places.begin()), std::make_move_iterator(places.end()));
    int busy = 0;
    std::atomic<bool> isChanged = false;
    auto const work = [&] {
        struct Contents {
            Place place;
            std::vector<FileTree::Item> items;
            std::int64_t modified { 0 };
        };
        std::vector<Contents> mine;
        for (;;) {
            {
                std::unique_lock lock(mutex);
                isMore.wait(lock, [&] { return !waiting.empty() || busy == 0 || isCancelled; });
                if (waiting.empty() || isCancelled)
                    break;
                // Several at once, but not more than leaves something for the others
                auto const count = std::clamp<std::size_t>(waiting.size() / 16, 1, 64);
                mine.clear();
                for (std::size_t i = 0; i < count; ++i) {
                    mine.push_back({ std::move(waiting.back()), {}, 0 });
                    waiting.pop_back();
                }
                ++busy;
            }
            for (auto& each : mine)
                ReadDirectory(each.place.path, each.items, each.modified);
            std::vector<Place> found;
            {
                std::unique_lock lock(m_tree.Mutex());
                bool isDifferent = false;
                for (auto& each : mine) {
                    for (auto const id : m_tree.Update(each.place.id, each.items, each.modified, isDifferent)) {
                        auto path = (each.place.path == "/" ? "" : each.place.path) + '/' + std::string(m_tree.NameOf(id));
                        if (!IsLeftOut(path))
                            found.push_back({ std::move(path), id });
                    }
                }
                if (isDifferent)
                    isChanged = true;
            }
            {
                std::unique_lock const lock(mutex);
                std::move(found.begin(), found.end(), std::back_inserter(waiting));
                --busy;
            }
            isMore.notify_all();
        }
        isMore.notify_all();
    };
    if (waiting.empty())
        return false;
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < Workers(); ++i)
        threads.emplace_back(work);
    work();
    for (auto& thread : threads)
        thread.join();
    return isChanged;
}

bool Crawler::Refresh(std::atomic<bool> const& isCancelled)
{
    if (m_roots.empty())
        FindMounts();
    std::vector<Place> places;
    bool isChanged = false;
    {
        std::unique_lock lock(m_tree.Mutex());
        // For tests, folders that hang in the air: their parents have nothing else.
        for (auto const& root : m_roots) {
            Id at = FileTree::Root;
            for (std::size_t from = 1; from < root.size();) {
                auto const to = std::min(root.find('/', from), root.size());
                auto const path = root.substr(0, to);
                auto id = m_tree.Find(path);
                if (id == None) {
                    bool isDifferent = false;
                    auto const added = m_tree.Update(at, { { root.substr(from, to - from), 0, 0, true } }, -1, isDifferent);
                    id = added.empty() ? None : added[0];
                    isChanged = true;
                }
                if (id == None)
                    break;
                at = id;
                from = to + 1;
            }
        }
        // What was mounted there before is gone.
        for (auto const& path : m_leftOut) {
            if (auto const id = m_tree.Find(path); id != None && m_tree.IsDirectory(id) && m_tree.DirectoryOf(id).firstChild != None) {
                m_tree.Update(id, {}, -1, isChanged);
                isChanged = true;
            }
        }
    }
    // Which directories have another time than when they were read? The time also changes
    // when something else is mounted there.
    std::vector<FileTree::Directory> directories;
    {
        std::shared_lock lock(m_tree.Mutex());
        directories = m_tree.Directories();
    }
    std::mutex mutex;
    std::vector<std::string> gone;
    InParallel(directories.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        std::vector<Place> mine;
        for (auto i = from; i < to && !isCancelled;) {
            // Only for a moment at a time, as others want to change the tree.
            std::vector<std::pair<Place, std::int64_t>> some;
            {
                std::shared_lock lock(m_tree.Mutex());
                for (auto const end = std::min(i + 256, to); i < end; ++i) {
                    auto const id = directories[i].entry;
                    if (id != None && m_tree.IsThere(id))
                        some.push_back({ { m_tree.PathOf(id), id }, directories[i].modified });
                }
            }
            for (auto& [place, modified] : some) {
                if (IsLeftOut(place.path))
                    continue;
                if (!m_roots.empty() && std::ranges::none_of(m_roots, [&](auto const& root) { return place.path == root || place.path.starts_with(root + '/'); }))
                    continue;
                struct stat info {};
                // One that is gone is found with its parent.
                if (::lstat(place.path.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && TimeOf(info) != modified)
                    mine.push_back(std::move(place));
            }
        }
        std::unique_lock const lock(mutex);
        std::move(mine.begin(), mine.end(), std::back_inserter(places));
    });
    return Read(std::move(places), isCancelled) || isChanged;
}

void Crawler::Watch([[maybe_unused]] std::string const& folder)
{
#ifdef __linux__
    if (m_notify < 0)
        return;
    // What is near comes first, in case there are too many.
    std::deque<std::pair<std::string, Id>> waiting;
    std::shared_lock lock(m_tree.Mutex());
    if (auto const id = m_tree.Find(folder); id != None && m_tree.IsDirectory(id))
        waiting.emplace_back(folder, id);
    std::vector<std::string> wanted;
    std::unordered_map<Id, std::vector<Id>> below;
    for (auto const& directory : m_tree.Directories()) {
        if (directory.entry != None && directory.entry != FileTree::Root && !m_tree.NameOf(directory.entry).starts_with('.'))
            below[m_tree.ParentOf(directory.entry)].push_back(directory.entry);
    }
    while (!waiting.empty() && wanted.size() < s_mostWatched) {
        auto const [path, id] = std::move(waiting.front());
        waiting.pop_front();
        wanted.push_back(path);
        // Nobody looks for what programs put there by the thousand.
        for (auto const child : below[id]) {
            if (auto const name = m_tree.NameOf(child); name != "node_modules" && name != "CMakeFiles" && name != "target")
                waiting.emplace_back(path + '/' + std::string(name), child);
        }
    }
    lock.unlock();
    for (auto const& path : wanted) {
        if (m_watches.contains(path))
            continue;
        if (m_watches.size() >= s_mostWatched)
            break;
        int const watch = ::inotify_add_watch(m_notify, path.c_str(), IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ONLYDIR | IN_DONT_FOLLOW | IN_EXCL_UNLINK);
        if (watch < 0)
            continue;
        m_watched[watch] = path;
        m_watches[path] = watch;
    }
#endif
}

bool Crawler::ReadChanges()
{
#ifdef __linux__
    std::set<std::string> changed;
    alignas(inotify_event) char buffer[64 * 1024];
    for (;;) {
        auto const size = ::read(m_notify, buffer, sizeof buffer);
        if (size <= 0)
            break;
        for (char const* at = buffer; at < buffer + size;) {
            auto const* event = reinterpret_cast<inotify_event const*>(at);
            at += sizeof(inotify_event) + event->len;
            auto const it = m_watched.find(event->wd);
            if (it == m_watched.end())
                continue;
            if (event->mask & IN_IGNORED) {
                m_watches.erase(it->second);
                m_watched.erase(it);
            } else {
                changed.insert(it->second);
            }
        }
    }
    std::vector<Place> places;
    {
        std::shared_lock lock(m_tree.Mutex());
        for (auto const& path : changed) {
            if (auto const id = m_tree.Find(path); id != None && m_tree.IsDirectory(id))
                places.push_back({ path, id });
        }
    }
    static std::atomic<bool> const s_never = false;
    return !places.empty() && Read(std::move(places), s_never);
#else
    return false;
#endif
}

}

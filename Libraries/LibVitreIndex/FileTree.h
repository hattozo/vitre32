// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <filesystem>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

namespace Vitre::Index {

using Id = std::uint32_t;
inline constexpr Id None = ~Id(0);

// The names of all files of the computer, in memory. All names lie behind each other in
// one block, which is what makes searching them fast. Whoever reads holds the mutex shared,
// and who changes something alone.
class FileTree {
public:
    struct Item {
        std::string name;
        std::uint64_t size { 0 };
        std::int64_t modified { 0 }; // seconds
        bool isDirectory { false };
    };
    struct Directory {
        Id entry;
        Id firstChild { None };
        std::int64_t modified { -1 }; // nanoseconds; -1 until it was read
    };

    FileTree() { Clear(); }
    void Clear();
    void Forget(); // and gives the memory back

    static constexpr Id Root = 0;
    Id Size() const { return Id(m_parents.size()); }
    bool IsThere(Id id) const { return m_flags[id] & Exists; }
    bool IsDirectory(Id id) const { return m_flags[id] & IsFolder; }
    std::string_view NameOf(Id id) const { return { m_names.data() + m_starts[id], m_starts[id + 1] - m_starts[id] - 1 }; }
    Id ParentOf(Id id) const { return m_parents[id]; }
    std::uint64_t SizeOf(Id id) const { return IsDirectory(id) ? 0 : m_sizes[id]; }
    std::int64_t ModifiedOf(Id id) const { return m_modified[id]; }
    std::string PathOf(Id) const;
    Id Find(std::string_view path) const; // None if it isn't known
    std::uint64_t Files() const { return m_files; }
    std::uint64_t Folders() const { return m_folders; }

    // All names, each with a zero behind it, and where that of an entry begins
    std::string_view Names() const { return { m_names.data(), m_names.size() }; }
    std::vector<std::uint32_t> const& Starts() const { return m_starts; }

    std::vector<Directory> const& Directories() const { return m_directories; }
    Directory const& DirectoryOf(Id id) const { return m_directories[m_sizes[id]]; }

    // What is in the directory now. Returns the directories in it that are new.
    std::vector<Id> Update(Id directory, std::vector<Item> const& items, std::int64_t modified, bool& isChanged);
    void Remove(Id); // with everything below it

    // The place of an entry among all names in their order, or None for one that is new.
    // Compute() takes a moment, but needs the mutex only shared; Take() needs it alone.
    struct Order {
        std::vector<Id> ids;
        std::vector<std::uint32_t> ranks;
    };
    Order Compute() const;
    void Take(Order&& order) { m_order = std::move(order); }
    std::vector<Id> const& ByName() const { return m_order.ids; }
    std::uint32_t RankOf(Id id) const { return id < m_order.ranks.size() ? m_order.ranks[id] : None; }
    // How many names are not in that order yet
    Id Unranked() const { return Size() - Id(m_order.ranks.size()); }
    // As in lists: capital letters count as small ones.
    static int Compare(std::string_view, std::string_view);
    int CompareNames(Id a, Id b) const;

    // Entries that are gone leave holes. Without them, all get other numbers.
    Id Holes() const { return m_holes; }
    void Compact();
    // Gives back what growing has set aside, once most of it is known.
    void Shrink();

    bool Save(std::filesystem::path const&) const;
    // False if there is no such file, or it is damaged or of another version.
    bool Load(std::filesystem::path const&);

    std::shared_mutex& Mutex() const { return m_mutex; }

private:
    enum Flag : std::uint8_t { Exists = 1, IsFolder = 2 };
    Id Add(Id parent, Item const&);

    std::vector<char> m_names;
    std::vector<std::uint32_t> m_starts; // one more than there are entries
    std::vector<Id> m_parents;
    std::vector<Id> m_next; // the next one in the same directory
    std::vector<std::uint8_t> m_flags;
    std::vector<std::uint64_t> m_sizes; // of a directory, its number in m_directories
    std::vector<std::uint32_t> m_modified;
    std::vector<Directory> m_directories;
    Order m_order;
    std::uint64_t m_files { 0 };
    std::uint64_t m_folders { 0 };
    Id m_holes { 0 };
    mutable std::shared_mutex m_mutex;
};

// Does the work for all numbers up to `count` on all processors, in pieces.
template<typename F>
void InParallel(std::size_t count, F const& work);

unsigned Workers(); // at most 8

}

#include <algorithm>
#include <thread>

namespace Vitre::Index {

template<typename F>
void InParallel(std::size_t count, F const& work)
{
    std::size_t const workers = std::min<std::size_t>(Workers(), count / 4096 + 1);
    auto const from = [&](std::size_t i) { return count * i / workers; };
    std::vector<std::thread> threads;
    for (std::size_t i = 1; i < workers; ++i)
        threads.emplace_back([&, i] { work(from(i), from(i + 1), i); });
    work(from(0), from(1), std::size_t(0));
    for (auto& thread : threads)
        thread.join();
}

}

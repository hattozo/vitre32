// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Plan.h"

#include <cstdint>
#include <map>
#include <set>

namespace Vitre::Backup {

// A file as it was saved once
struct Version {
    enum class Kind : char { File = 'f', Folder = 'd', Link = 'l' };
    Kind kind { Kind::File };
    std::uint64_t size { 0 };
    std::int64_t modified { 0 }; // seconds since 1970
    int backup { 0 };  // which of Store::Backups()
    int volume { 0 };  // of that
};

// All backups of a user in one place:
//
//   Vitre32 Backup/COMPUTER-USER/Backup Set 2026-12-29 190000/
//       2026-12-29 190000.catalog       which files there are, and in which volume
//       2026-12-29 190000-1.tar.zst     each with about a gigabyte of files, and in parts
//                                       (.000, .001), as FAT32 has no large files
//       2027-01-03 190000.catalog       only what is new since then
//
// So nothing but tar and zstd is needed to get at the files. A catalog is written last.
class Store {
public:
    explicit Store(std::filesystem::path root, std::string const& owner = ThisOwner());

    static std::string ThisOwner(); // COMPUTER-USER
    // All that have backups there
    static std::vector<std::string> Owners(std::filesystem::path const& root);

    struct One {
        std::string set;
        std::string name; // "2026-12-29 190000"
        std::filesystem::path Catalog(std::filesystem::path const& directory) const { return directory / set / (name + ".catalog"); }
    };
    // The oldest first
    std::vector<One> const& Backups() const { return m_backups; }
    std::filesystem::path const& Directory() const { return m_directory; }

    using Files = std::map<std::string, Version, std::less<>>;
    // The newest version of each file up to this backup, all if it is negative. Those that
    // were deleted since then are still in it, as one may look for just these. Damaged lines
    // are left out.
    Files Read(int upTo = -1) const;
    // Only of the set of the last backup, and only what still was there at that time, by
    // which one can see what is new
    Files Current() const;

    struct Set {
        std::string name;
        std::time_t first { 0 };
        std::time_t last { 0 };
        std::uint64_t bytes { 0 };
    };
    std::vector<Set> Sets() const;
    // Only one of ours. Returns false if it could not be removed.
    bool Remove(std::string const& set);
    std::vector<std::filesystem::path> Parts(One const&, int volume) const;

    static std::time_t TimeOf(std::string const& name); // or 0
    static std::string NameOf(std::time_t);

private:
    void ReadCatalog(int backup, Files&, std::set<std::string>* gone) const;

    std::filesystem::path m_directory;
    std::vector<One> m_backups;
};

}

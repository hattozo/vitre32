// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Bytes.h"

#include <filesystem>

namespace Vitre::Import {

// Runs 7-Zip, which reads ISO images, cabinets and Windows images. Without a
// shell, so names can contain anything. All of it throws Error.
namespace SevenZip {

// Unpacks files, without their directories. An archive can also be the directory of a
// disc, or of anything else that has its files. Those that the archive doesn't
// have are left out. "*.??_" and the like also work. If some can't be unpacked, the
// others are there all the same when it throws.
void Extract(std::filesystem::path const& archive, std::vector<std::string> const& names, std::filesystem::path const& to);
// The same with their directories
void ExtractTree(std::filesystem::path const& archive, std::vector<std::string> const& names, std::filesystem::path const& to);

// Unpacks each of the cabinets.
void ExpandAll(std::vector<std::filesystem::path> const& cabinets, std::filesystem::path const& to);

}

// Makes a WAV file of a sound in another format, with ffmpeg, which is only needed for
// that. Returns false if it is not installed or can't read the sound.
bool ConvertSound(std::filesystem::path const& from, std::filesystem::path const& to);

// Nothing but a regular file, up to 64 MiB.
std::vector<std::uint8_t> ReadFile(std::filesystem::path const&);

// Private to the user, and removed at the end.
class TemporaryDirectory {
public:
    // Within `parent`, so that renaming to there works.
    explicit TemporaryDirectory(std::filesystem::path const& parent);
    ~TemporaryDirectory();
    TemporaryDirectory(TemporaryDirectory const&) = delete;
    TemporaryDirectory& operator=(TemporaryDirectory const&) = delete;
    std::filesystem::path const& Path() const { return m_path; }

private:
    std::filesystem::path m_path;
};

}

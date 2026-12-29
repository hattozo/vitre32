// SPDX-License-Identifier: BSD-2-Clause
#include "PictureCache.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre::PictureCache {

namespace fs = std::filesystem;

static constexpr std::size_t s_worthIt = 256 * 1024; // bytes

namespace {

struct Header {
    char magic[8] { 'V', 'i', 't', 'r', 'e', 'P', 'x', '1' };
    std::int64_t seconds { 0 }; // when the original was changed
    std::int64_t nanoseconds { 0 };
    std::uint64_t size { 0 }; // of the original
    std::uint64_t inode { 0 };
    std::int32_t width { 0 };
    std::int32_t height { 0 };
    std::uint64_t rest[2] {}; // so that the pixels are well aligned
};
static_assert(sizeof(Header) == 64);

}

static std::optional<Header> Describe(fs::path const& file)
{
    struct stat info {};
    if (::stat(file.c_str(), &info) != 0)
        return {};
    Header header;
#ifdef __APPLE__
    header.seconds = info.st_mtime;
#else
    header.seconds = info.st_mtim.tv_sec;
    header.nanoseconds = info.st_mtim.tv_nsec;
#endif
    header.size = std::uint64_t(info.st_size);
    header.inode = std::uint64_t(info.st_ino);
    return header;
}

static fs::path PlaceOf(fs::path const& file, bool isPremultiplied)
{
    auto const* cache = std::getenv("XDG_CACHE_HOME");
    auto const* home = std::getenv("HOME");
    fs::path const directory = cache && *cache == '/' ? fs::path(cache) : home && *home == '/' ? fs::path(home) / ".cache" : fs::path();
    if (directory.empty())
        return {};
    std::uint64_t hash = 0xcbf29ce484222325; // FNV-1a
    for (unsigned char const c : file.string() + (isPremultiplied ? "+" : "-"))
        hash = (hash ^ c) * 0x100000001b3;
    char name[32];
    std::snprintf(name, sizeof name, "%016llx", static_cast<unsigned long long>(hash));
    return directory / "Vitre32/Pictures" / name;
}

std::optional<Picture> Find(fs::path const& file, bool isPremultiplied)
{
    auto const place = PlaceOf(file, isPremultiplied);
    if (place.empty())
        return {};
    int const descriptor = ::open(place.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (descriptor < 0)
        return {};
    std::optional<Picture> picture;
    struct stat info {};
    Header header;
    auto const expected = Describe(file);
    // Only what this user has made, and only if it is as long as it says.
    if (expected && ::fstat(descriptor, &info) == 0 && info.st_uid == ::geteuid() && ::read(descriptor, &header, sizeof header) == ssize_t(sizeof header)
        && std::memcmp(&header, &*expected, offsetof(Header, width)) == 0 && header.width > 0 && header.height > 0 && header.width <= 16384 && header.height <= 16384) {
        auto const length = sizeof header + std::size_t(header.width) * std::size_t(header.height) * 4;
        if (std::uint64_t(info.st_size) == length) {
            // It is never written to again, only replaced.
            if (auto* data = ::mmap(nullptr, length, PROT_READ, MAP_SHARED, descriptor, 0); data != MAP_FAILED)
                picture = Picture { header.width, header.height,
                    std::shared_ptr<std::uint32_t const>(reinterpret_cast<std::uint32_t const*>(static_cast<char const*>(data) + sizeof header), [data, length](auto*) { ::munmap(data, length); }) };
        }
    }
    ::close(descriptor);
    return picture;
}

bool Keep(fs::path const& file, bool isPremultiplied, int width, int height, std::vector<std::uint32_t> const& pixels)
{
    auto const place = PlaceOf(file, isPremultiplied);
    auto header = Describe(file);
    if (pixels.size() * 4 < s_worthIt || place.empty() || !header)
        return false;
    header->width = width;
    header->height = height;
    std::error_code ec;
    fs::create_directories(place.parent_path(), ec);
    auto temporary = place.string() + ".XXXXXX";
    int const descriptor = ::mkstemp(temporary.data()); // only for this user
    if (descriptor < 0)
        return false;
    auto const write = [&](void const* data, std::size_t size) {
        for (auto const* from = static_cast<char const*>(data); size > 0;) {
            auto const count = ::write(descriptor, from, size);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                return false;
            from += count;
            size -= std::size_t(count);
        }
        return true;
    };
    bool isGood = write(&*header, sizeof *header) && write(pixels.data(), pixels.size() * 4);
    isGood = ::close(descriptor) == 0 && isGood;
    if (isGood)
        fs::rename(temporary, place, ec);
    if (!isGood || ec)
        ::unlink(temporary.c_str());
    return isGood && !ec;
}

}

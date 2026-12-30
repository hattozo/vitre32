// SPDX-License-Identifier: BSD-2-Clause
#include "WelcomePicture.h"

#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre {

static constexpr std::int64_t s_longest = 60000; // milliseconds
static constexpr int s_perFrame = 83;

static std::int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

namespace {
struct Header {
    char magic[8];
    char start[40]; // which start of the computer, as the clock begins anew with each
    char output[64];
    std::int64_t written;
    std::int32_t width, height, ringX, ringY, ringSize, ringCount;
    std::int32_t playsStart, reserved;
};
}

static constexpr char s_magic[8] = { 'V', 'W', 'e', 'l', 'c', 'o', 'm', '2' };

static std::string Start()
{
    std::string id;
    std::ifstream("/proc/sys/kernel/random/boot_id") >> id;
    return id.substr(0, 36);
}

int WelcomePicture::Frame(int count) { return count > 0 ? int(Now() / s_perFrame % count) : 0; }

std::filesystem::path WelcomePicture::File()
{
    auto const* test = std::getenv("VITRE_TEST_WELCOME");
    return test && *test ? test : "/var/lib/Vitre32/Login/Welcome";
}

bool WelcomePicture::Save(std::filesystem::path const& path) const
{
    if (pixels.size() != std::size_t(width) * std::size_t(height) || ring.size() != std::size_t(ringSize) * std::size_t(ringSize) * std::size_t(ringCount))
        return false;
    Header header {};
    std::memcpy(header.magic, s_magic, sizeof s_magic);
    Start().copy(header.start, sizeof header.start - 1);
    output.copy(header.output, sizeof header.output - 1);
    header.written = Now();
    header.width = width;
    header.height = height;
    header.ringX = ringX;
    header.ringY = ringY;
    header.ringSize = ringSize;
    header.ringCount = ringCount;
    header.playsStart = playsStart;
    auto const other = path.string() + ".new";
    std::ofstream file(other, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<char const*>(&header), sizeof header);
    file.write(reinterpret_cast<char const*>(pixels.data()), std::streamsize(pixels.size() * 4));
    file.write(reinterpret_cast<char const*>(ring.data()), std::streamsize(ring.size() * 4));
    file.close();
    std::error_code ec;
    if (file && ::chmod(other.c_str(), 0644) == 0)
        std::filesystem::rename(other, path, ec);
    else
        ec = std::make_error_code(std::errc::io_error);
    if (ec)
        ::unlink(other.c_str());
    return !ec;
}

std::optional<WelcomePicture> WelcomePicture::Load(std::filesystem::path const& path, bool alsoOwn)
{
    int const fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return {};
    struct Closer {
        int fd;
        ~Closer() { ::close(fd); }
    } const closer { fd };
    auto const read = [fd](void* target, std::size_t size) {
        auto* at = static_cast<char*>(target);
        while (size > 0) {
            auto const count = ::read(fd, at, size);
            if (count <= 0)
                return false;
            at += count;
            size -= std::size_t(count);
        }
        return true;
    };
    struct stat status {};
    Header header {};
    if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || (!alsoOwn && status.st_uid == ::getuid()) || !read(&header, sizeof header))
        return {};
    header.start[sizeof header.start - 1] = header.output[sizeof header.output - 1] = '\0';
    auto const age = Now() - header.written;
    if (std::memcmp(header.magic, s_magic, sizeof s_magic) != 0 || header.start != Start() || age < 0 || age > s_longest)
        return {};
    auto const within = [](int value, int least, int most) { return value >= least && value <= most; };
    if (!within(header.width, 1, 16384) || !within(header.height, 1, 16384) || !within(header.ringSize, 0, 512) || !within(header.ringCount, 0, 200) || !within(header.ringX, 0, 16384) || !within(header.ringY, 0, 16384))
        return {};
    auto const pixels = std::size_t(header.width) * std::size_t(header.height);
    auto const ring = std::size_t(header.ringSize) * std::size_t(header.ringSize) * std::size_t(header.ringCount);
    if (std::uint64_t(status.st_size) != sizeof header + (pixels + ring) * 4)
        return {};
    WelcomePicture picture { header.output, header.width, header.height, {}, header.ringX, header.ringY, header.ringSize, header.ringCount, {}, header.playsStart != 0, age };
    picture.pixels.resize(pixels);
    picture.ring.resize(ring);
    if (!read(picture.pixels.data(), pixels * 4) || !read(picture.ring.data(), ring * 4))
        return {};
    return picture;
}

}

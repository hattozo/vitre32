// SPDX-License-Identifier: BSD-2-Clause
#include "Share.h"

#include "Bytes.h"
#include "Importer.h"
#include "SevenZip.h"

#include <LibVitreCore/ConfigFile.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Vitre::Import {

namespace fs = std::filesystem;

static constexpr auto s_directoryMode = fs::perms(0755);
static constexpr auto s_fileMode = fs::perms(0644);
static constexpr std::uintmax_t s_largestPicture = 64 << 20;

static void CopyFile(fs::path const& from, fs::path const& to)
{
    struct Descriptor {
        int fd;
        ~Descriptor()
        {
            if (fd >= 0)
                ::close(fd);
        }
    };
    auto const fail = [](fs::path const& path) { throw Error(path.string() + ": " + std::strerror(errno)); };
    // Not blocking, should it have become a pipe
    Descriptor const in { ::open(from.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) };
    struct stat info {};
    if (in.fd < 0 || ::fstat(in.fd, &info) != 0)
        fail(from);
    if (!S_ISREG(info.st_mode))
        throw Error(from.string() + " is not a file");
    Descriptor const out { ::open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644) };
    if (out.fd < 0)
        fail(to);
    std::array<char, 65536> buffer;
    for (;;) {
        auto const count = ::read(in.fd, buffer.data(), buffer.size());
        if (count == 0)
            break;
        if (count < 0)
            fail(from);
        for (ssize_t done = 0; done < count;) {
            auto const written = ::write(out.fd, buffer.data() + done, std::size_t(count - done));
            if (written < 0)
                fail(to);
            done += written;
        }
    }
}

static void CopyDirectory(fs::path const& from, fs::path const& to, int depth)
{
    if (depth > 8)
        throw Error(from.string() + " has too many levels");
    fs::create_directory(to);
    fs::permissions(to, s_directoryMode); // whatever the umask says
    for (auto const& entry : fs::directory_iterator(from)) {
        auto const target = to / entry.path().filename();
        auto const type = entry.symlink_status().type();
        if (type == fs::file_type::directory) {
            CopyDirectory(entry.path(), target, depth + 1);
        } else if (type == fs::file_type::regular) {
            CopyFile(entry.path(), target);
            fs::permissions(target, s_fileMode);
        } else if (type == fs::file_type::symlink) {
            // Icons with several names link to a file beside them.
            auto const other = fs::read_symlink(entry.path());
            if (other.has_parent_path() || other == ".." || other == ".")
                throw Error(entry.path().string() + " leads elsewhere");
            fs::create_symlink(other, target);
        } else {
            throw Error(entry.path().string() + " is not a file");
        }
    }
}

fs::path Share(fs::path const& import, fs::path const& target)
{
    try {
        auto const manifest = ConfigFile::Load(import / "Manifest.ini");
        auto const edition = manifest ? manifest->Get("Import", "Edition").value_or("") : "";
        if (!IsSupported(edition))
            throw Error(import.string() + " has no artwork of Windows");
        // Directories that this makes are for everyone, too.
        auto const before = ::umask(022);
        struct Restore {
            mode_t mask;
            ~Restore() { ::umask(mask); }
        } const restore { before };
        fs::create_directories(target);
        TemporaryDirectory const work(target);
        CopyDirectory(import, work.Path() / "New", 0);
        // Where someone keeps their ISO is nobody else's business.
        auto shared = ConfigFile::Load(work.Path() / "New/Manifest.ini").value_or(ConfigFile {});
        shared.Remove("Import", "Iso");
        if (!shared.Save(work.Path() / "New/Manifest.ini"))
            throw Error("could not write to " + target.string());
        fs::permissions(work.Path() / "New/Manifest.ini", s_fileMode);
        auto const result = target / edition;
        std::error_code ec;
        fs::rename(result, work.Path() / "Old", ec); // there may be none
        fs::rename(work.Path() / "New", result, ec);
        if (ec) {
            std::error_code ignored;
            fs::rename(work.Path() / "Old", result, ignored);
            throw Error("could not write " + result.string() + ": " + ec.message());
        }
        ShareLanguages(import.parent_path().parent_path() / "Languages", target.parent_path() / "Languages");
        return result;
    } catch (fs::filesystem_error const& error) {
        throw Error(error.what());
    }
}

void ShareLanguages(fs::path const& languages, fs::path const& target)
{
    std::error_code ec;
    try {
        for (fs::directory_iterator it(languages, ec), end; !ec && it != end; it.increment(ec)) {
            auto const name = it->path().filename().string();
            bool const isName = name.size() <= 12 && std::ranges::all_of(name, [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; });
            if (!isName || it->symlink_status().type() != fs::file_type::directory)
                continue;
            auto const before = ::umask(022);
            struct Restore {
                mode_t mask;
                ~Restore() { ::umask(mask); }
            } const restore { before };
            fs::create_directories(target);
            TemporaryDirectory const work(target);
            CopyDirectory(it->path(), work.Path() / "New", 0);
            std::error_code ignored;
            fs::rename(target / name, work.Path() / "Old", ignored);
            fs::rename(work.Path() / "New", target / name);
        }
    } catch (fs::filesystem_error const& error) {
        throw Error(error.what());
    }
}

bool IsNewer(fs::path const& import, fs::path const& shared)
{
    auto const format = [](fs::path const& directory) {
        auto const manifest = ConfigFile::Load(directory / "Manifest.ini");
        return manifest ? std::atoi(manifest->Get("Import", "Format").value_or("").c_str()) : 0;
    };
    int const old = format(shared);
    return old > 0 && format(import) > old;
}

fs::path SharedImports()
{
    auto const* other = std::getenv("VITRE_TEST_LOGIN_IMPORTS");
    return other ? other : "/usr/local/share/Vitre32/Windows";
}

bool HasBootScreen(fs::path const& import)
{
    std::error_code ec;
    return fs::exists(import / "Bitmaps/BootScreen.png", ec) || fs::exists(import / "Bitmaps/BootFlag.png", ec);
}

int ShareNewer(fs::path const& imports, fs::path const& target)
{
    int count = 0;
    for (auto const* edition : { "2000", "XP", "Vista", "7" }) {
        if (!IsNewer(imports / edition, target / edition))
            continue;
        Share(imports / edition, target);
        ++count;
    }
    return count;
}

void ShareSettings(fs::path const& settings, fs::path const& target, std::string const& chosen, fs::path const& picture)
{
    auto const mine = ConfigFile::Load(settings).value_or(ConfigFile {});
    auto const before = ConfigFile::Load(target).value_or(ConfigFile {});
    ConfigFile shared;
    auto const take = [&](std::string const& section, std::initializer_list<char const*> keys) {
        for (auto const* key : keys) {
            if (auto const value = mine.Get(section, key))
                shared.Set(section, key, *value);
        }
    };
    // Without the artwork of that version, the usual look is better.
    auto const own = [&](char const* key) { return mine.Get("Login", key) ? mine.Get("Login", key) : before.Get("Login", key); };
    auto const edition = !chosen.empty() ? chosen : own("Edition") ? *own("Edition") : mine.Get("Shell", "Edition").value_or("");
    if (own("Edition") && *own("Edition") == edition)
        shared.Set("Login", "Edition", edition);
    if (auto const orb = own("ShowOrb"))
        shared.Set("Login", "ShowOrb", *orb == "true" ? "true" : "false");
    std::error_code missing;
    if (IsSupported(edition) && fs::is_directory(target.parent_path().parent_path().parent_path() / "Windows" / edition, missing))
    {
        take("Shell", { "WelcomeScreen" });
        shared.Set("Shell", "Edition", edition);
    }
    // Only if its texts were copied as well
    if (auto const language = mine.Get("Shell", "Language"); language && language->find('/') == std::string::npos
        && (*language == "en" || fs::is_directory(target.parent_path().parent_path().parent_path() / "Languages" / *language, missing)))
        shared.Set("Shell", "Language", *language);
    take("Display", { "Main" });
    take("Keyboard", { "Layout", "Variant", "Options" });
    for (auto const& section : mine.Sections()) {
        if (section.starts_with("Monitor "))
            take(section, { "Mode", "Scale", "Position" });
    }
    auto const mask = ::umask(022);
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    // Only this one place can be its background, whatever the settings say.
    auto const background = target.parent_path() / "Background";
    if (!picture.empty()) {
        std::error_code ignored;
        if (fs::file_size(picture, ignored) > s_largestPicture)
            throw Error(picture.string() + " is too large");
        auto const next = background.string() + ".new";
        fs::remove(next, ignored);
        CopyFile(picture, next);
        fs::permissions(next, s_fileMode);
        fs::rename(next, background);
        shared.Set("Login", "Background", background.string());
    } else if (own("Background").value_or("").empty()) {
        std::error_code ignored;
        fs::remove(background, ignored);
    } else if (std::error_code missing; fs::is_regular_file(background, missing)) {
        shared.Set("Login", "Background", background.string());
    }
    bool const saved = shared.Save(target);
    ::umask(mask);
    if (saved)
        fs::permissions(target, s_fileMode, ec);
    if (!saved || ec)
        throw Error("could not write " + target.string());
}

}

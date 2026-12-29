// SPDX-License-Identifier: BSD-2-Clause
#include "QtParts.h"

#include <LibVitreCore/XdgPaths.h>

#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace Vitre::QtParts {

namespace fs = std::filesystem;

static std::string Series(std::string const& version) { return version.substr(0, version.rfind('.')); }

std::vector<fs::path> RebuiltDirs(std::string const& qtVersion)
{
    auto const name = qtVersion + '-' + std::to_string(Interface);
    std::vector<fs::path> dirs;
    if (auto const* only = std::getenv("VITRE_TEST_QT_PARTS"))
        return { fs::path(only) / name };
    dirs.push_back(fs::path("/var/lib/Vitre32/QtParts") / name);
    // Never what a user has built, for root
    if (::geteuid() != 0 && ::geteuid() == ::getuid())
        dirs.push_back(XdgPaths::DataHome() / "Vitre32/QtParts" / name);
    return dirs;
}

static std::vector<fs::path> Dirs(std::string const& qtVersion)
{
    if (std::getenv("VITRE_TEST_QT_PARTS"))
        return RebuiltDirs(qtVersion);
    std::vector<fs::path> dirs;
    // Beside the program or the plugin that this is in, when it wasn't installed
    static char const s_here = 0;
    Dl_info info {};
    std::error_code ec;
    if (::dladdr(&s_here, &info) != 0 && info.dli_fname) {
        auto const file = fs::canonical(info.dli_fname[0] == '/' ? fs::path(info.dli_fname) : fs::path("/proc/self/exe"), ec);
        for (auto const* where : { "QtParts", "../QtParts", "../../QtParts" }) {
            if (auto dir = file.parent_path() / where; !file.empty() && fs::is_directory(dir, ec))
                dirs.push_back(std::move(dir));
        }
    }
    dirs.emplace_back(VITRE_QT_PARTS_DIR);
    for (auto& dir : RebuiltDirs(qtVersion))
        dirs.push_back(std::move(dir));
    return dirs;
}

static void* Open(char const* part, std::string const& qtVersion, char const* function)
{
    void* similar = nullptr;
    for (auto const& dir : Dirs(qtVersion)) {
        std::error_code ec;
        auto const file = dir / (std::string(part) + ".so");
        if (!fs::is_regular_file(file, ec))
            continue;
        // All names at once, or a program would end in the middle of something.
        auto* library = ::dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!library) {
            if (auto const* why = ::dlerror())
                std::fprintf(stderr, "Vitre32: %s\n", why);
            continue;
        }
        auto* builtFor = reinterpret_cast<char const* (*)()>(::dlsym(library, "VitreQtVersion"));
        auto* interface = reinterpret_cast<int (*)()>(::dlsym(library, "VitreInterface"));
        auto* found = ::dlsym(library, function);
        if (builtFor && interface && found && interface() == Interface) {
            if (builtFor() == qtVersion)
                return found;
            // Qt only changes what is its own from one minor version to the next, as far as known.
            if (!similar && Series(builtFor()) == Series(qtVersion)) {
                similar = found;
                continue;
            }
        }
        ::dlclose(library);
    }
    return similar;
}

static std::string QtVersion(void* library)
{
    if (auto const* pretended = std::getenv("VITRE_TEST_QT_VERSION"))
        return pretended;
    auto* version = reinterpret_cast<char const* (*)()>(::dlsym(library, "qVersion"));
    return version ? version() : "";
}

void* Find(char const* part, char const* function)
{
    auto const version = QtVersion(RTLD_DEFAULT);
    auto* found = version.empty() ? nullptr : Open(part, version, function);
    if (!found)
        std::fprintf(stderr, "Vitre32: nothing here fits Qt %s (%s). To build it: vitre32 rebuild-qt\n", version.c_str(), part);
    return found;
}

State Look()
{
    State state;
    int ends[2];
    if (::pipe(ends) != 0)
        return state;
    // In a process of its own: Qt would stay in the memory of this one.
    if (pid_t const child = ::fork(); child == 0) {
        ::close(ends[0]);
        auto* qt = ::dlopen("libQt6Core.so.6", RTLD_NOW | RTLD_GLOBAL);
        auto const version = qt ? QtVersion(qt) : "";
        auto const text = version + (!version.empty() && Open(Panels, version, "VitrePanels") && Open(PlatformTheme, version, "VitrePlatformTheme") ? "+" : "-");
        auto const written = ::write(ends[1], text.data(), text.size());
        ::_exit(written < 0);
    } else if (child > 0) {
        ::close(ends[1]);
        char text[64];
        ssize_t const length = ::read(ends[0], text, sizeof text);
        ::waitpid(child, nullptr, 0);
        if (length > 0) {
            state.qtVersion.assign(text, std::size_t(length) - 1);
            state.isReady = text[length - 1] == '+';
        }
    } else {
        ::close(ends[1]);
    }
    ::close(ends[0]);
    return state;
}

}

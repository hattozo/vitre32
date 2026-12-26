// SPDX-License-Identifier: BSD-2-Clause
#include "OwnWine.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreImport/ResourcePatcher.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <tuple>
#include <unistd.h>

namespace Vitre::Wine {

namespace fs = std::filesystem;
using Import::PortableExecutable;

static constexpr char const* s_version = "2"; // raise it when this makes something else

fs::path OwnWineDir() { return XdgPaths::DataHome() / "Vitre32/OwnWine"; }

namespace {

struct Installed {
    fs::path root;      // such as /usr
    fs::path libraries; // below it, such as "lib/wine"
    fs::path program;   // as found in $PATH
};

std::vector<std::uint8_t> Read(fs::path const& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw Import::Error("cannot read " + path.string());
    return { std::istreambuf_iterator<char>(in), {} };
}

std::optional<Installed> FindWine()
{
    std::error_code ec;
    auto const* path = std::getenv("PATH");
    std::istringstream directories(path ? path : "/usr/local/bin:/usr/bin:/bin");
    for (std::string directory; std::getline(directories, directory, ':');) {
        if (directory.empty() || directory == (OwnWineDir() / "path").string())
            continue;
        auto const program = fs::path(directory) / "wine";
        if (::access(program.c_str(), X_OK) != 0)
            continue;
        auto const real = fs::canonical(program, ec);
        if (ec)
            return {};
        // Some distributions have a script there, or programs for each word size.
        std::ifstream in(real, std::ios::binary);
        if (char magic[4] {}; !in.read(magic, 4) || std::string_view(magic, 4) != "\x7f" "ELF")
            return {};
        auto const root = real.parent_path().parent_path();
        if (real.parent_path().filename() != "bin" || !fs::exists(root / "bin/wineserver", ec))
            return {};
        for (auto const* libraries : { "lib/wine", "lib64/wine", "lib/x86_64-linux-gnu/wine" }) {
            auto const all = root / libraries;
            if (fs::exists(all / "x86_64-unix/ntdll.so", ec) && fs::exists(all / "x86_64-windows/user32.dll", ec))
                return Installed { root, libraries, program };
        }
        return {};
    }
    return {};
}

// What it was made from
std::string Stamp(Installed const& wine, fs::path const& originals)
{
    std::ostringstream text;
    text << s_version << '\n' << wine.program.string() << '\n';
    for (auto const& path : { wine.root / "bin/wineserver", wine.root / wine.libraries / "x86_64-windows/user32.dll", originals / "user32.dll", originals / "imageres.dll" }) {
        std::error_code ec;
        text << path.string() << ' ' << fs::file_size(path, ec) << ' ' << fs::last_write_time(path, ec).time_since_epoch().count() << '\n';
    }
    return text.str();
}

std::string Quoted(fs::path const& path)
{
    std::string text = "'";
    for (char const c : path.string())
        text += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return text + '\'';
}

void WriteScript(fs::path const& file, fs::path const& own, fs::path const& installed, fs::path const& server, fs::path const& copy)
{
    std::ofstream(file) << "#!/bin/sh\n# Written by Vitre32: see OwnWine.h in its source code.\n"
                        << "cmp -s " << Quoted(server) << ' ' << Quoted(copy) << " && exec " << Quoted(own) << " \"$@\"\n"
                        << "exec " << Quoted(installed) << " \"$@\"\n";
    fs::permissions(file, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec);
}

// Numbers in shell32.dll and imageres.dll of the same things
constexpr std::pair<std::uint32_t, std::uint32_t> s_newerIcons[] = {
    { 1, 2 },   // a file of an unknown kind
    { 3, 15 },  // a program
    { 4, 3 },   // a folder
    { 5, 5 },   // an open one
    { 6, 28 },  // drives
    { 7, 28 },
    { 151, 69 }, // settings
    { 152, 102 }, // text
    { 153, 68 }, // commands
    { 154, 67 }, // a library
};

void Patch(fs::path const& from, fs::path const& to, fs::path const& originals)
{
    auto const name = from.filename().string();
    bool const isUser = name == "user32.dll";
    bool const isShell = name == "shell32.dll";
    bool const isRegistry = name == "regedit.exe";
    auto const data = Read(originals / (isUser ? "user32.dll" : isShell ? "shell32.dll" : isRegistry ? "regedit.exe" : "comctl32.dll"));
    PortableExecutable const windows((Import::Bytes(data)));
    Import::ResourcePatcher patcher(Read(from));
    if (isUser) {
        // An application, stop, question, warning, information, Windows' flag
        for (auto const& [id, original] : { std::pair { 32512u, 100u }, { 32513u, 103u }, { 32514u, 102u }, { 32515u, 101u }, { 32516u, 104u }, { 32517u, 105u } })
            patcher.ReplaceIcon(id, windows, original);
    } else if (isShell) {
        // Since Windows Vista, those that Explorer shows are in another file, and the
        // ones here are older.
        std::error_code ec;
        bool const hasNewer = fs::exists(originals / "imageres.dll", ec);
        auto const newer = hasNewer ? Read(originals / "imageres.dll") : std::vector<std::uint8_t> {};
        auto const isNewer = [hasNewer](std::uint32_t id) { return hasNewer && std::any_of(std::begin(s_newerIcons), std::end(s_newerIcons), [id](auto const& icon) { return icon.first == id; }); };
        // Wine has the same numbers.
        for (auto const& icon : windows.Names({ PortableExecutable::GroupIcon, {} })) {
            if (icon.text.empty() && !isNewer(icon.id))
                patcher.ReplaceIcon(icon.id, windows, icon.id);
        }
        if (hasNewer) {
            PortableExecutable const images((Import::Bytes(newer)));
            for (auto const& [id, original] : s_newerIcons)
                patcher.ReplaceIcon(id, images, original);
        }
    } else if (isRegistry) {
        // Its own. The small ones in its lists are drawn with 16 colors, for which those
        // of Windows Vista are not made.
        patcher.ReplaceIcon(100, windows, 100);
    } else {
        // Of toolbars: standard, view and history, each small and large
        for (auto const id : { 120u, 121u, 124u, 125u, 130u, 131u })
            patcher.ReplaceToolbar(id, windows, id);
        // Windows Vista keeps the old ones there, but its Explorer has the same in one
        // long picture in the new look: history, standard and view, one after another.
        if (std::error_code ec; fs::exists(originals / "imageres.dll", ec)) {
            auto const shell = Read(originals / "shell32.dll");
            PortableExecutable const pictures((Import::Bytes(shell)));
            for (bool const isLarge : { false, true }) {
                auto const found = pictures.Find({ PortableExecutable::Bitmap, {} }, { 0, isLarge ? "IDB_TB_SH_DEF_24" : "IDB_TB_SH_DEF_16" });
                int const side = isLarge ? 24 : 16;
                if (!found)
                    continue;
                auto const all = Import::ReadDib(*found);
                for (auto const& [id, first, count] : { std::tuple { 130u, 0, 5 }, { 120u, 5, 15 }, { 124u, 20, 12 } }) {
                    if (all.height != side || all.width < (first + count) * side)
                        continue;
                    Import::Image part(count * side, side);
                    for (int y = 0; y < side; ++y) {
                        for (int x = 0; x < part.width; ++x)
                            part.At(x, y) = all.At(first * side + x, y);
                    }
                    patcher.ReplaceBitmap(id + (isLarge ? 1 : 0), part);
                }
            }
        }
    }
    auto const result = patcher.Finish();
    std::ofstream out(to, std::ios::binary);
    out.write(reinterpret_cast<char const*>(result.data()), std::streamsize(result.size()));
    if (!out.flush())
        throw Import::Error("cannot write " + to.string());
}

void Build(Installed const& wine, fs::path const& originals, fs::path const& target, fs::path const& final)
{
    auto const libraries = target / wine.libraries;
    fs::create_directories(target / "bin");
    fs::create_directories(target / "path");
    fs::create_directories(libraries);
    fs::create_directory_symlink(wine.root / "share", target / "share");
    // It finds the others from where it is itself, so this can't be a link.
    fs::copy_file(fs::canonical(wine.program), target / "bin/wine");
    fs::copy_file(wine.root / "bin/wineserver", target / "bin/wineserver");
    WriteScript(target / "path/wine", final / "bin/wine", wine.program, wine.root / "bin/wineserver", final / "bin/wineserver");
    // "winecfg" and others are the same program under other names.
    for (auto const& entry : fs::directory_iterator(wine.program.parent_path())) {
        std::error_code ec;
        auto const name = entry.path().filename();
        if (!entry.is_symlink(ec) || fs::read_symlink(entry.path(), ec).filename() != "wine")
            continue;
        fs::create_symlink("wine", target / "bin" / name);
        WriteScript(target / "path" / name, final / "bin" / name, entry.path(), wine.root / "bin/wineserver", final / "bin/wineserver");
    }
    for (auto const& directory : fs::directory_iterator(wine.root / wine.libraries)) {
        auto const name = directory.path().filename();
        if (!directory.is_directory()) {
            fs::create_symlink(directory.path(), libraries / name);
            continue;
        }
        fs::create_directory(libraries / name);
        for (auto const& entry : fs::directory_iterator(directory)) {
            auto const file = entry.path().filename().string();
            auto const to = libraries / name / file;
            if (file == "user32.dll" || file == "shell32.dll" || file == "comctl32.dll" || file == "comctl32_v6.dll" || (file == "regedit.exe" && fs::exists(originals / file)))
                Patch(entry.path(), to, originals);
            else if (file == "ntdll.so" || file == "wine" || file == "wine-preloader" || file == "wine64" || file == "wine64-preloader")
                fs::copy_file(entry.path(), to); // these look for the others, too
            else
                fs::create_symlink(entry.path(), to);
        }
    }
}

}

bool UpdateOwnWine(fs::path const& originals)
{
    auto const target = OwnWineDir();
    std::error_code ec;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const wine = FindWine();
    if (!wine || originals.empty() || !fs::exists(originals / "user32.dll", ec) || !fs::exists(originals / "comctl32.dll", ec)
        || !settings.GetBool("Wine", "OwnIcons").value_or(true)) {
        fs::remove_all(target, ec);
        return false;
    }
    auto const stamp = Stamp(*wine, originals);
    {
        std::ifstream in(target / "Stamp");
        if (std::string const old { std::istreambuf_iterator<char>(in), {} }; old == stamp)
            return true;
    }
    auto const next = fs::path(target.string() + ".new");
    fs::remove_all(next, ec);
    try {
        Build(*wine, originals, next, target);
        std::ofstream(next / "Stamp") << stamp;
        fs::remove_all(target);
        fs::rename(next, target);
        return true;
    } catch (std::exception const& error) {
        Log(LogLevel::Warning, "WineStyle", std::string("Wine keeps its own icons: ") + error.what());
    }
    fs::remove_all(next, ec);
    fs::remove_all(target, ec); // what is there is for another Wine
    return false;
}

}

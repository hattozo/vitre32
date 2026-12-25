// SPDX-License-Identifier: BSD-2-Clause
#include "Prefix.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

namespace Vitre::Wine {

namespace fs = std::filesystem;

static std::string ReadText(fs::path const& path)
{
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
}

// All or nothing, as the file with the old values must never be a part of them.
static bool WriteText(fs::path const& path, std::string const& text)
{
    auto const unfinished = fs::path(path.string() + ".new");
    {
        std::ofstream file(unfinished, std::ios::binary);
        if (!file.write(text.data(), std::streamsize(text.size())).flush())
            return false;
    }
    std::error_code ec;
    fs::rename(unfinished, path, ec);
    return !ec;
}

Prefix::Prefix(fs::path path)
    : m_path(std::move(path))
{
}

std::vector<Prefix> Prefix::All()
{
    std::vector<fs::path> paths;
    auto const* chosen = std::getenv("WINEPREFIX");
    paths.push_back(chosen && *chosen ? fs::path(chosen) : XdgPaths::Home() / ".wine");
    if (auto const settings = ConfigFile::Load(XdgPaths::SettingsFile())) {
        std::istringstream list(settings->Get("Wine", "Prefixes").value_or(""));
        for (std::string path; std::getline(list, path, ':');)
            paths.emplace_back(path);
    }
    std::vector<Prefix> prefixes;
    for (auto const& path : paths) {
        std::error_code ec;
        auto const real = fs::canonical(path, ec);
        if (ec || !path.is_absolute() || !fs::is_regular_file(real / "system.reg", ec))
            continue;
        if (std::none_of(prefixes.begin(), prefixes.end(), [&](auto const& other) { return other.Path() == real; }))
            prefixes.emplace_back(real);
    }
    return prefixes;
}

fs::path Prefix::StateFile(char const* extension) const
{
    // Its path as a name, which stays readable.
    std::string name;
    for (char const c : m_path.string())
        name += c == '/' ? std::string("%2F") : c == '%' ? std::string("%25") : std::string(1, c);
    return XdgPaths::DataHome() / "Vitre32/Wine" / (name + extension);
}

bool Prefix::Regedit(std::vector<std::string> const& arguments) const
{
    pid_t const pid = ::fork();
    if (pid < 0)
        return false;
    if (pid == 0) {
        ::setenv("WINEPREFIX", m_path.c_str(), 1);
        ::setenv("WINEDEBUG", "-all", 1);
        // Nothing that opens windows or writes menu entries.
        ::setenv("WINEDLLOVERRIDES", "winemenubuilder.exe,mscoree,mshtml=d", 1);
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        if (int const null = ::open("/dev/null", O_RDWR); null >= 0) {
            ::dup2(null, STDIN_FILENO);
            ::dup2(null, STDOUT_FILENO);
            ::dup2(null, STDERR_FILENO);
        }
        std::vector<std::string> words { "wine", "regedit" };
        words.insert(words.end(), arguments.begin(), arguments.end());
        std::vector<char*> argv;
        for (auto& word : words)
            argv.push_back(word.data());
        argv.push_back(nullptr);
        ::execvp("wine", argv.data());
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// Works whatever drives the user has set up.
static std::string WindowsPath(fs::path const& path) { return "\\\\?\\unix" + path.string(); }

static std::pair<std::string, std::string> Lower(RegistryValue const& value)
{
    auto const lower = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
        return text;
    };
    return { lower(value.key), lower(value.name) };
}

bool Prefix::Save(std::vector<RegistryValue> const& values) const
{
    auto const saved = StateFile(".before.reg");
    std::error_code ec;
    // They may be there also if the last session could not restore them. A newer
    // version of this program, or another sound scheme, may set more than that.
    bool const isFirst = !fs::exists(saved, ec);
    auto const known = isFirst ? std::map<std::pair<std::string, std::string>, std::string> {} : ParseExport(FromUtf16(ReadText(saved)));
    std::vector<RegistryValue> old;
    for (auto const& value : values) {
        if (!known.contains(Lower(value)))
            old.push_back(value);
    }
    if (old.empty())
        return true;
    std::map<std::pair<std::string, std::string>, std::string> before;
    auto const exported = StateFile(".export");
    std::string last;
    for (auto const& value : old) {
        if (value.key == last)
            continue;
        last = value.key;
        fs::remove(exported, ec);
        // A key that doesn't exist leaves no file.
        Regedit({ "/E", WindowsPath(exported), value.key });
        before.merge(ParseExport(FromUtf16(ReadText(exported))));
    }
    fs::remove(exported, ec);
    // There are always some colors. If not, reading them went wrong.
    if (before.empty() && isFirst)
        return false;
    for (auto& value : old) {
        auto const found = before.find(Lower(value));
        value.data = found == before.end() ? std::string() : found->second;
    }
    auto text = ToRegFile(old);
    if (!isFirst) // without another first line
        text = FromUtf16(ReadText(saved)) + text.substr(text.find('\n') + 1);
    return WriteText(saved, ToUtf16(text));
}

bool Prefix::Apply(std::vector<RegistryValue> const& values)
{
    std::error_code ec;
    fs::create_directories(StateFile("").parent_path(), ec);
    auto const text = ToUtf16(ToRegFile(values));
    auto const applied = StateFile(".reg");
    if (ReadText(applied) == text)
        return true;
    if (!Save(values)) {
        Log(LogLevel::Warning, "WineStyle", "could not save the old look of " + m_path.string() + ", so it keeps it");
        return false;
    }
    auto const next = StateFile(".next.reg");
    bool const ok = WriteText(next, text) && Regedit({ "/S", WindowsPath(next) });
    if (ok)
        fs::rename(next, applied, ec);
    return ok;
}

bool Prefix::Restore()
{
    std::error_code ec;
    auto const saved = StateFile(".before.reg");
    if (!fs::exists(saved, ec))
        return true;
    if (!Regedit({ "/S", WindowsPath(saved) }))
        return false; // the file stays for another try
    fs::remove(saved, ec);
    fs::remove(StateFile(".reg"), ec);
    return true;
}

}

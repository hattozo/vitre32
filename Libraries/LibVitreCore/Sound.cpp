// SPDX-License-Identifier: BSD-2-Clause
#include "Sound.h"

#include "ConfigFile.h"
#include "XdgPaths.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <spawn.h>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace Vitre::Sound {

namespace fs = std::filesystem;

std::string CurrentScheme()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
    return settings ? settings->Get("Sounds", "Scheme").value_or(DefaultScheme) : DefaultScheme;
}

std::vector<std::string> Schemes()
{
    std::vector<std::string> names;
    for (auto const& resources : XdgPaths::ResourceDirs()) {
        std::error_code ec;
        for (fs::directory_iterator it(resources / "SoundSchemes", ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() == ".ini")
                names.push_back(it->path().stem().string());
        }
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

std::optional<fs::path> Find(std::string const& file)
{
    if (file.empty())
        return {};
    if (file[0] != '/')
        return XdgPaths::FindResource("Sounds/" + file);
    std::error_code ec;
    return fs::is_regular_file(file, ec) ? std::optional<fs::path>(file) : std::nullopt;
}

std::optional<fs::path> FileFor(std::string_view event, std::string const& scheme)
{
    if (scheme.find('/') != std::string::npos)
        return {};
    auto const path = XdgPaths::FindResource("SoundSchemes/" + scheme + ".ini");
    auto const file = path ? ConfigFile::Load(*path) : std::nullopt;
    return file ? Find(file->Get("Sounds", event).value_or("")) : std::nullopt;
}

// PipeWire, PulseAudio, ALSA, OpenBSD and NetBSD
static std::vector<std::string> FindPlayer()
{
    for (auto const& command : std::vector<std::vector<std::string>> { { "pw-play" }, { "paplay" }, { "aplay", "-q" }, { "aucat", "-i" }, { "audioplay" } }) {
        auto const* path = std::getenv("PATH");
        std::istringstream directories(path ? path : "/usr/local/bin:/usr/bin:/bin");
        for (std::string directory; std::getline(directories, directory, ':');) {
            if (::access((directory + '/' + command[0]).c_str(), X_OK) == 0)
                return command;
        }
    }
    return {};
}

int VolumePercent()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
    return std::clamp(settings ? settings->GetInt("Sounds", "Volume").value_or(100) : 100, 0, 100);
}

static std::vector<std::string> const& Player()
{
    static auto const s_player = FindPlayer();
    return s_player;
}

static bool CanPlay()
{
    auto const* silent = std::getenv("VITRE_NO_SOUNDS");
    return !(silent && *silent) && !Player().empty() && VolumePercent() > 0;
}

static std::vector<std::string> CommandFor(fs::path const& file)
{
    auto command = Player();
    int const percent = VolumePercent();
    // Cubic, like the volume of everything else.
    if (command[0] == "pw-play")
        command.push_back("--volume=" + std::to_string(percent * percent / 10000.0 * percent / 100));
    else if (command[0] == "paplay")
        command.push_back("--volume=" + std::to_string(65536 * percent / 100));
    command.push_back(file.string());
    return command;
}

// The shell ends at once, so nobody has to wait for the player.
static void RunInBackground(std::string const& script, std::vector<std::string> const& player)
{
    std::vector<std::string> command { "/bin/sh", "-c", "{ " + script + "; } </dev/null >/dev/null 2>&1 &", "sh" };
    command.insert(command.end(), player.begin(), player.end());
    std::vector<char*> arguments;
    for (auto& argument : command)
        arguments.push_back(argument.data());
    arguments.push_back(nullptr);
    pid_t pid = -1;
    if (::posix_spawn(&pid, arguments[0], nullptr, nullptr, arguments.data(), environ) != 0)
        return;
    while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) { }
}

void PlayFile(fs::path const& file)
{
    if (CanPlay())
        RunInBackground("\"$@\"", CommandFor(file));
}

void PlayAtStart(std::string_view event)
{
    auto const file = CanPlay() ? FileFor(event, CurrentScheme()) : std::nullopt;
    if (!file)
        return;
    // Without a sound card, players either fail at once or play for the made-up output
    // "auto_null", which nobody can hear. The one after that is the real one.
    static constexpr char const* script = R"(
output() {
    case $1 in
    pw-play) command -v wpctl >/dev/null || { echo any; return; }; timeout 2 wpctl inspect @DEFAULT_AUDIO_SINK@ | grep node.name ;;
    paplay) command -v pactl >/dev/null || { echo any; return; }; timeout 2 pactl get-default-sink ;;
    *) echo any ;;
    esac
}
tries=0
while [ $tries -lt 80 ]; do
    case $(output "$1") in
    "" | *auto_null*) ;;
    *) "$@" && exit ;;
    esac
    tries=$((tries + 1))
    sleep 0.25
done
"$@")"; // maybe the system only says it in another way
    RunInBackground(script, CommandFor(*file));
}

void Play(std::string_view event)
{
    // Printing a binary file can ask for thousands.
    using Clock = std::chrono::steady_clock;
    static std::string s_event;
    static Clock::time_point s_last;
    auto const now = Clock::now();
    if (s_event == event && now - s_last < std::chrono::milliseconds(250))
        return;
    s_event = event;
    s_last = now;
    if (auto const file = FileFor(event, CurrentScheme()))
        PlayFile(*file);
}

std::chrono::milliseconds LengthOf(fs::path const& file)
{
    std::ifstream in(file, std::ios::binary);
    std::array<unsigned char, 32> header {};
    if (!in.read(reinterpret_cast<char*>(header.data()), header.size()) || std::memcmp(header.data(), "RIFF", 4) != 0 || std::memcmp(&header[8], "WAVEfmt ", 8) != 0)
        return {};
    auto const bytesPerSecond = header[28] | header[29] << 8 | header[30] << 16 | std::uint64_t(header[31]) << 24;
    std::error_code ec;
    auto const size = fs::file_size(file, ec);
    if (ec || bytesPerSecond == 0)
        return {};
    return std::chrono::milliseconds(size * 1000 / bytesPerSecond);
}

std::chrono::milliseconds PlayAtEnd(std::string_view event)
{
    if (!CanPlay())
        return {};
    auto const file = FileFor(event, CurrentScheme());
    if (!file)
        return {};
    PlayFile(*file);
    // The player needs a moment to start.
    return std::min(LengthOf(*file) + std::chrono::milliseconds(300), std::chrono::milliseconds(6000));
}

}

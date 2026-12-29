// SPDX-License-Identifier: BSD-2-Clause
// Gives programs that run in Wine the look of the current color scheme, and the
// icons and sounds of Windows, and
// their old look back when the session ends:
//   WineStyle              follows the settings until it is told to end
//   WineStyle --restore    only brings the old look back
//
// From the settings file:
//
//   [Wine]
//   Restyle=true           by default only in a session of its own
//   Prefixes=/a:/b         besides $WINEPREFIX or ~/.wine
//   OwnIcons=true          see OwnWine.h
#include "OwnWine.h"
#include "Prefix.h"

#include <LibVitreCore/ChangeWatcher.h>
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreFont/FontSettings.h>

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Vitre;

static volatile std::sig_atomic_t s_stop = 0;

static bool IsWanted()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
    // Around a nested session, another desktop's programs still use Wine.
    return (settings ? settings->GetBool("Wine", "Restyle") : std::nullopt).value_or(!std::getenv("VITRE_NESTED"));
}

static void RestoreAll()
{
    for (auto& prefix : Wine::Prefix::All()) {
        if (!prefix.Restore())
            Log(LogLevel::Warning, "WineStyle", "could not restore the look of " + prefix.Path().string());
    }
}

static std::string Signature()
{
    std::string signature;
    for (auto const& path : { XdgPaths::SettingsFile(), Theme::ActivePath() }) {
        struct stat info {};
        ::stat(path.c_str(), &info);
        signature += path.string() + ':' + std::to_string(info.st_ino) + ':' + std::to_string(info.st_mtim.tv_sec) + '.' + std::to_string(info.st_mtim.tv_nsec) + '\n';
    }
    return signature;
}

int main(int argc, char** argv)
{
    std::vector<std::string> const arguments(argv + 1, argv + argc);
    if (arguments == std::vector<std::string> { "--restore" }) {
        RestoreAll();
        return 0;
    }
    if (!arguments.empty()) {
        std::cerr << "Usage: WineStyle [--restore]\n";
        return 2;
    }
    struct sigaction action {};
    action.sa_handler = [](int) { s_stop = 1; };
    for (int const signal : { SIGTERM, SIGINT, SIGHUP })
        ::sigaction(signal, &action, nullptr);

    // Signals only come while it waits, or one right before that would be missed.
    sigset_t blocked;
    sigset_t usual;
    ::sigemptyset(&blocked);
    for (int const signal : { SIGTERM, SIGINT, SIGHUP })
        ::sigaddset(&blocked, signal);
    ::sigprocmask(SIG_BLOCK, &blocked, &usual);
    ChangeWatcher watcher;
    std::string last;
    while (!s_stop) {
        if (auto const now = Signature(); now != last) {
            last = now;
            if (IsWanted()) {
                Wine::UpdateOwnWine(XdgPaths::FindResource("Wine").value_or(std::filesystem::path {}));
                auto const fonts = XdgPaths::FindResource("Fonts").value_or(std::filesystem::path {});
                auto const theme = Theme::LoadActive().value_or(Theme {});
                auto values = Wine::ValuesFor(theme, fonts, FontSettings::Load(theme).antialias);
                auto const icons = Wine::IconValues(XdgPaths::FindResource("Wine").value_or(std::filesystem::path {}));
                auto const sounds = Wine::SoundValues([scheme = Sound::CurrentScheme()](std::string const& event) { return Sound::FileFor(event, scheme).value_or(std::filesystem::path {}); });
                for (auto const& own : Wine::StyleValues(Theme::ActivePath())) {
                    std::erase_if(values, [&](auto const& value) { return value.key == own.key && value.name == own.name; });
                    values.push_back(own);
                }
                values.insert(values.end(), icons.begin(), icons.end());
                values.insert(values.end(), sounds.begin(), sounds.end());
                for (auto& prefix : Wine::Prefix::All()) {
                    if (!s_stop)
                        prefix.Apply(values);
                }
            } else {
                RestoreAll();
            }
        }
        // Until one of these files changes, or a signal comes
        watcher.Watch({ XdgPaths::SettingsFile(), Theme::ActivePath() });
        if (Signature() != last)
            continue;
        pollfd waiting { watcher.Descriptor(), POLLIN, 0 };
        timespec const patience { watcher.Descriptor() >= 0 ? 60 : 1, 0 };
        if (::ppoll(&waiting, watcher.Descriptor() >= 0 ? 1 : 0, &patience, &usual) > 0) {
            ::usleep(100000); // more follow
            watcher.Drain();
        }
    }
    RestoreAll();
}

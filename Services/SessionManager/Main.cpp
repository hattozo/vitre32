// SPDX-License-Identifier: BSD-2-Clause
// Starts a Vitre32 session. It runs in up to three steps, each replacing or
// starting the next one:
//
//   SessionManager                    sets up the environment
//   dbus-run-session SessionManager   only if there is no message bus yet
//   WindowServer -- SessionManager --components
//                                     keeps the taskbar and so on running
#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreCore/Language.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/NextSession.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/SafeMode.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtParts/QtParts.h>
#include <LibVitreFont/FontSettings.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <iostream>
#include <map>
#include <poll.h>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace Vitre;

namespace {

constexpr char const* s_name = "SessionManager";

// The directory with Vitre32's programs: next to this one, or where they are
// installed.
fs::path ProgramDir(char const* self)
{
    std::error_code ec;
    if (std::strchr(self, '/')) {
        auto const dir = fs::canonical(self, ec).parent_path();
        if (!ec && fs::exists(dir / "WindowServer", ec))
            return dir;
    }
    return VITRE_LIBEXEC_DIR;
}

[[noreturn]] void Execute(std::vector<std::string> arguments)
{
    std::vector<char*> pointers;
    for (auto& argument : arguments)
        pointers.push_back(argument.data());
    pointers.push_back(nullptr);
    ::execvp(pointers[0], pointers.data());
    Log(LogLevel::Error, s_name, arguments[0] + ": " + std::strerror(errno));
    ::_exit(127);
}

pid_t Start(std::vector<std::string> const& arguments)
{
    pid_t const pid = ::fork();
    if (pid == 0) {
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        Execute(arguments);
    }
    return pid;
}

bool IsSet(char const* name)
{
    auto const* value = std::getenv(name);
    return value && *value;
}

bool IsInstalled(char const* program)
{
    auto const* path = std::getenv("PATH");
    std::string rest = path ? path : "/usr/local/bin:/usr/bin:/bin";
    for (std::size_t start = 0; start <= rest.size();) {
        auto const end = std::min(rest.find(':', start), rest.size());
        if (::access((rest.substr(start, end - start) + '/' + program).c_str(), X_OK) == 0)
            return true;
        start = end + 1;
    }
    return false;
}

// A login manager creates this directory, but not every system has one.
bool EnsureRuntimeDir()
{
    if (std::getenv("XDG_RUNTIME_DIR"))
        return true;
    auto const path = "/tmp/vitre32-runtime-" + std::to_string(::getuid());
    struct stat st {};
    if (::mkdir(path.c_str(), 0700) != 0 && errno != EEXIST)
        return false;
    // Someone else could have put something there.
    if (::lstat(path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid() || (st.st_mode & 077))
        return false;
    ::setenv("XDG_RUNTIME_DIR", path.c_str(), 1);
    return true;
}

fs::path LogFile()
{
    auto const dir = XdgPaths::StateHome() / "Vitre32";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir / "Session.log";
}

int StartSession(char const* self, std::vector<std::string> const& serverOptions)
{
    NextSession::Apply();
    auto const programs = ProgramDir(self);
    bool const nested = std::getenv("WAYLAND_DISPLAY") || std::getenv("DISPLAY");

    if (!EnsureRuntimeDir()) {
        std::cerr << "SessionManager: XDG_RUNTIME_DIR is not set, and no safe directory could be created\n";
        return 1;
    }
    if (!std::getenv("DBUS_SESSION_BUS_ADDRESS")) {
        std::error_code ec;
        auto const bus = fs::path(std::getenv("XDG_RUNTIME_DIR")) / "bus";
        if (fs::is_socket(bus, ec)) {
            ::setenv("DBUS_SESSION_BUS_ADDRESS", ("unix:path=" + bus.string()).c_str(), 1);
        } else if (IsInstalled("dbus-run-session")) {
            std::vector<std::string> command { "dbus-run-session", "--", programs / "SessionManager" };
            command.insert(command.end(), serverOptions.begin(), serverOptions.end());
            Execute(command);
        } else {
            Log(LogLevel::Warning, s_name, "dbus-run-session not found; some programs may not work");
        }
    }

    // The compositor will cover the console, so keep messages in a file.
    if (!nested) {
        auto const log = LogFile();
        // The last session's log may explain why there is a new one.
        std::error_code ec;
        fs::rename(log, log.string() + ".old", ec);
        // A login screen shows the console for a moment before and after the
        // session, so nothing may stand there, not even a cursor. Whoever
        // starts this from a shell wants to know, and needs the cursor later.
        if (std::getenv("XDG_SESSION_DESKTOP")) {
            if (::isatty(STDOUT_FILENO))
                std::cout << "\033[H\033[2J\033[?25l" << std::flush;
        } else {
            std::cout << "Starting Vitre32. Messages go to " << log.string() << std::endl;
        }
        if (int const fd = ::open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600); fd >= 0) {
            ::dup2(fd, STDOUT_FILENO);
            ::dup2(fd, STDERR_FILENO);
            ::close(fd);
        }
        ::setenv("XDG_SESSION_TYPE", "wayland", 1);
    }

    // Before the compositor loads anything.
    ::waitpid(Start({ programs / "ImportWindows", "--use-prepared" }), nullptr, 0);

    std::vector<std::string> command { programs / "WindowServer" };
    command.insert(command.end(), serverOptions.begin(), serverOptions.end());
    command.insert(command.end(), { "--start-early", "--", programs / "SessionManager", "--components" });
    if (nested)
        ::setenv("VITRE_NESTED", "1", 1);
    Execute(command);
}

// Programs based on Chromium, such as Claude, Discord and most browsers, only
// know a few desktops by name. On others they save passwords unprotected or not
// at all, so point them to the password store that this user has.
void ChoosePasswordStore()
{
    std::error_code ec;
    bool hasWallet = false; // the directory alone means nothing
    for (fs::directory_iterator it(XdgPaths::DataHome() / "kwalletd", ec), end; !ec && it != end; it.increment(ec))
        hasWallet = hasWallet || it->path().extension() == ".kwl";
    if (IsInstalled("kwalletd6") && hasWallet) {
        // The same as in KDE, so that everything saved there is found.
        ::setenv("XDG_CURRENT_DESKTOP", "Vitre32:KDE", 1);
        ::setenv("KDE_SESSION_VERSION", "6", 1);
    } else {
        // Any implementation of the Secret Service, such as gnome-keyring.
        ::setenv("GNOME_DESKTOP_SESSION_ID", "this-is-deprecated", 1);
    }
}

// The environment of the programs that the message bus starts. Another desktop
// may be running on the same bus, and gets its own back afterwards.
class ActivationEnvironment {
public:
    void Set()
    {
        if (!IsInstalled("dbus-update-activation-environment"))
            return;
        // Only systemd can tell what it was before.
        if (IsInstalled("systemctl")) {
            for (auto const& line : Output("systemctl --user show-environment 2>/dev/null")) {
                auto const equals = line.find('=');
                auto const name = line.substr(0, equals);
                if (equals != std::string::npos && std::find(std::begin(s_names), std::end(s_names), name) != std::end(s_names))
                    m_before[name] = Unquoted(line.substr(equals + 1));
            }
        }
        // Left over from a session of ours that crashed.
        if (auto const it = m_before.find("XDG_CURRENT_DESKTOP"); it != m_before.end() && it->second.starts_with("Vitre32"))
            m_before.clear();
        std::vector<std::string> command { "dbus-update-activation-environment" };
        for (auto const* name : s_names) {
            if (std::getenv(name))
                command.emplace_back(name);
        }
        ::waitpid(Start(command), nullptr, 0);
        m_isSet = true;
        // What systemd starts with each graphical session, such as the drivers of drawing
        // tablets. It has to know the variables above first.
        if (IsInstalled("systemctl"))
            ::waitpid(Start({ "systemctl", "--user", "--no-block", "--quiet", "start", "vitre32-session.target" }), nullptr, 0);
    }

    void Restore() const
    {
        if (!m_isSet)
            return;
        if (IsInstalled("systemctl"))
            ::waitpid(Start({ "systemctl", "--user", "--no-block", "--quiet", "stop", "vitre32-session.target" }), nullptr, 0);
        std::vector<std::string> set { "dbus-update-activation-environment" };
        std::vector<std::string> unset { "systemctl", "--user", "unset-environment" };
        for (auto const* name : s_names) {
            if (auto const it = m_before.find(name); it != m_before.end())
                set.push_back(it->first + '=' + it->second);
            else
                unset.emplace_back(name);
        }
        if (IsInstalled("systemctl"))
            ::waitpid(Start(unset), nullptr, 0);
        if (set.size() > 1)
            ::waitpid(Start(set), nullptr, 0);
    }

private:
    static constexpr char const* s_names[] = { "WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP", "KDE_SESSION_VERSION", "GNOME_DESKTOP_SESSION_ID",
        "QT_QPA_PLATFORM", "QT_QPA_PLATFORMTHEME", "QT_PLUGIN_PATH", "XDG_DATA_DIRS", "VITRE_RES_DIR", "XCURSOR_THEME", "XCURSOR_PATH", "XCURSOR_SIZE", "FONTCONFIG_FILE" };

    static std::vector<std::string> Output(char const* command)
    {
        std::vector<std::string> lines;
        auto* pipe = ::popen(command, "r");
        if (!pipe)
            return lines;
        std::string line;
        for (int c = std::fgetc(pipe); c != EOF; c = std::fgetc(pipe)) {
            if (c != '\n') {
                line.push_back(char(c));
                continue;
            }
            lines.push_back(std::exchange(line, {}));
        }
        ::pclose(pipe);
        return lines;
    }

    // systemd writes unusual values as $'...'.
    static std::string Unquoted(std::string const& value)
    {
        if (value.size() < 3 || !value.starts_with("$'") || !value.ends_with('\''))
            return value;
        std::string plain;
        for (std::size_t i = 2; i + 1 < value.size(); ++i) {
            if (value[i] == '\\' && i + 2 < value.size())
                ++i;
            plain.push_back(value[i]);
        }
        return plain;
    }

    std::map<std::string, std::string> m_before;
    bool m_isSet { false };
};

struct Component {
    std::string program;
    std::string firstArgument {}; // only when it is not started again
    bool isSession { true }; // the session ends when all of these are gone
    bool isVital { false };  // never give up on it
    pid_t pid { -1 };
    int failures { 0 };
    std::chrono::steady_clock::time_point started {};
};

volatile std::sig_atomic_t s_stop = 0;

// The compositor starts this before Xwayland is ready, for the desktop to be there sooner.
// The window of a program of X11 that is quicker than that would never be seen.
void WaitForXwayland(int ready)
{
    pollfd source { ready, POLLIN, 0 };
    if (ready >= 0)
        ::poll(&source, 1, 6000);
}

int RunComponents(char const* self)
{
    int ready = -1;
    if (auto const* number = std::getenv("VITRE_XWAYLAND_READY")) {
        ready = std::atoi(number);
        ::unsetenv("VITRE_XWAYLAND_READY");
        if (ready <= STDERR_FILENO || ::fcntl(ready, F_SETFD, FD_CLOEXEC) != 0)
            ready = -1;
    }
    int shown = -1; // see Sound::PlayAtSignal
    if (auto const* number = std::getenv("VITRE_DESKTOP_SHOWN")) {
        shown = std::atoi(number);
        ::unsetenv("VITRE_DESKTOP_SHOWN");
        if (shown <= STDERR_FILENO || ::fcntl(shown, F_SETFD, FD_CLOEXEC) != 0)
            shown = -1;
    }
    auto const programs = ProgramDir(self);
    // Wine with the icons of Windows, which WineStyle makes. Without one, the
    // directory does not exist.
    auto const* path = std::getenv("PATH");
    ::setenv("PATH", ((XdgPaths::DataHome() / "Vitre32/OwnWine/path").string() + ':' + (path && *path ? path : "/usr/local/bin:/usr/bin:/bin")).c_str(), 1);
    // The user's, before those that the desktop depends on.
    if (auto const file = ConfigFile::Load(XdgPaths::SettingsFile())) {
        for (auto const& name : file->Keys("Environment"))
            ::setenv(name.c_str(), file->Get("Environment", name).value_or("").c_str(), 1);
    }
    // Programs of others get the language of the desktop, too. That works even if the
    // system has no locale of it, unlike with LANG.
    if (auto const& language = Language(); !language.empty() && !std::getenv("LANGUAGE"))
        ::setenv("LANGUAGE", language.c_str(), 1);
    ::setenv("XDG_CURRENT_DESKTOP", "Vitre32", 1);
    ChoosePasswordStore();
    ::setenv("QT_QPA_PLATFORM", "wayland;xcb", 1);
    ::setenv("QT_QPA_PLATFORMTHEME", "vitre32", 1);
    ::setenv("GDK_BACKEND", "wayland,x11", 1);
    ::setenv("MOZ_ENABLE_WAYLAND", "1", 1);
    ::setenv("ELECTRON_OZONE_PLATFORM_HINT", "auto", 0);
    // Some distributions make Qt log to the journal instead of our file.
    ::setenv("QT_FORCE_STDERR_LOGGING", "1", 0);
    std::string plugins = VITRE_QT_PLUGIN_INSTALL_DIR;
    if (auto const* existing = std::getenv("QT_PLUGIN_PATH"))
        plugins = std::string(existing) + ':' + plugins;
    ::setenv("QT_PLUGIN_PATH", plugins.c_str(), 1);

    ::setenv("VITRE_SESSION_START", std::to_string(std::time(nullptr)).c_str(), 1);

    // Programs that the message bus starts need these too. A nested session
    // shares the bus with the desktop around it, which must keep its own.
    ActivationEnvironment activation;
    if (!std::getenv("VITRE_NESTED"))
        activation.Set();

    struct sigaction action {};
    action.sa_handler = [](int) { s_stop = 1; };
    ::sigaction(SIGTERM, &action, nullptr); // without SA_RESTART, to interrupt waitpid()
    ::sigaction(SIGINT, &action, nullptr);
    ::sigaction(SIGHUP, &action, nullptr);

    // Without panels, the session would end at once, again and again.
    if (!IsSet("VITRE_SKIP_SETUP") && !QtParts::Look().isReady) {
        pid_t const update = Start({ programs / "QtUpdate" });
        int status = 0;
        while (update > 0 && ::waitpid(update, &status, 0) < 0 && errno == EINTR) {
            if (s_stop) {
                ::kill(update, SIGTERM);
                return 0;
            }
        }
        if (!QtParts::Look().isReady)
            return 1;
    }

    // Before anything that it changes the look of.
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
    if (!IsSet("VITRE_SKIP_SETUP") && !(settings && settings->GetBool("Setup", "Done").value_or(false))) {
        ::setenv("VITRE_FIRST_SETUP", "1", 1); // nothing is running yet that it could confuse
        pid_t const setup = Start({ programs / "Setup" });
        ::unsetenv("VITRE_FIRST_SETUP");
        while (setup > 0 && ::waitpid(setup, nullptr, 0) < 0 && errno == EINTR) {
            if (s_stop) {
                ::kill(setup, SIGTERM);
                return 0;
            }
        }
        XdgPaths::SetCursorEnvironment();
    }
    // The setup may have brought other fonts.
    UseOwnFontConfiguration();

    std::vector<Component> components { { .program = "Desktop" }, { .program = "Taskbar" } };
    if (XdgPaths::IsSince("Vista"))
        components.push_back({ .program = "Sidebar", .isSession = false });
    // Always comes back, or a locked screen would stay locked.
    components.push_back({ .program = "LockScreen", .isSession = false, .isVital = true });
    // In a nested session, the desktop around it shows them.
    if (!std::getenv("VITRE_NESTED"))
        components.push_back({ .program = "Notifications", .isSession = false });
    if (!std::getenv("VITRE_NESTED") && IsInstalled("pkaction"))
        components.push_back({ .program = "PolkitAgent", .isSession = false });
    // It is only built where there is PipeWire. In a nested session, programs
    // ask the desktop around it.
    if (std::error_code ec; !std::getenv("VITRE_NESTED") && fs::exists(programs / "Portal", ec))
        components.push_back({ .program = "Portal", .firstArgument = "--take-over", .isSession = false });
    // For the searches of the start menu and Explorer. Before Windows Vista, only one
    // program needs it, and starts it.
    bool const isSafe = CurrentSafeMode() != SafeMode::None;
    if (auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()); !isSafe && !std::getenv("VITRE_NESTED") && !(std::getenv("VITRE_NO_INDEX") && *std::getenv("VITRE_NO_INDEX")) && XdgPaths::IsSince("Vista") && (!settings || settings->GetBool("Search", "Index").value_or(true)))
        components.push_back({ .program = "FileIndexer", .firstArgument = "--stay", .isSession = false });
    if (IsInstalled("wine"))
        components.push_back({ .program = "WineStyle", .isSession = false });
    using Clock = std::chrono::steady_clock;
    int running = 0;
    auto const start = [&](Component& component) {
        std::vector<std::string> command { programs / component.program };
        if (auto const argument = std::exchange(component.firstArgument, {}); !argument.empty())
            command.push_back(argument);
        component.pid = Start(command);
        component.started = Clock::now();
        running += component.isSession && component.pid > 0;
    };
    // First what the user is waiting for, as the screen is dark until then. None of
    // it wants anything from the wallet.
    for (auto& component : components) {
        if (component.isSession)
            start(component);
    }
    // In Windows Vista, that of the start is heard with the pearl of the login screen. That of
    // the logon begins as the screen fades into the desktop.
    auto const playSound = [&] {
        char const* const event = XdgPaths::IsSince("Vista") ? "WindowsLogon" : "SystemStart";
        if (shown < 0) {
            Sound::PlayAtStart(event);
            return;
        }
        Sound::PlayAtSignal(event, shown);
        ::close(shown);
    };
    if (XdgPaths::IsSince("Vista"))
        playSound();
    WaitForXwayland(ready);
    // PAM knows the password of the wallet from the logon, and waits for this
    // environment. Nothing that wants something from the wallet may come first.
    constexpr auto walletId = "pam_kwallet_init.desktop";
    if (IsSet("PAM_KWALLET5_LOGIN") && !std::getenv("VITRE_NESTED")) {
        for (auto const& entry : LoadAutostart()) {
            if (entry.id == walletId)
                ::waitpid(Start(entry.Command()), nullptr, 0);
        }
    }
    for (auto& component : components) {
        if (!component.isSession)
            start(component);
    }
    if (!XdgPaths::IsSince("Vista"))
        playSound();
    // Nothing that is there could tell that these are not.
    if (!std::getenv("VITRE_NESTED"))
        Start({ programs / "MissingParts", "--at-start" });
    // Once there is a tray for their icons. They have to end with the session, as
    // some have no window that would tell them.
    std::vector<pid_t> others;
    if (!isSafe && !std::getenv("VITRE_NESTED") && !IsSet("VITRE_NO_AUTOSTART")) {
        for (auto const& entry : LoadAutostart()) {
            auto const command = entry.Command();
            // Its window would ask for passwords besides ours (NetworkAgent).
            bool const isReplaced = entry.id == "nm-applet.desktop" && XdgPaths::ShowsNetwork();
            if (command.empty() || entry.id == walletId || isReplaced)
                continue;
            std::vector<std::string> all { "/bin/sh", "-c", "sleep 2; cd \"$1\" 2>/dev/null; shift; exec \"$@\"", "sh", entry.workingDirectory.empty() ? XdgPaths::Home().string() : entry.workingDirectory,
                programs / "StartProgram", entry.id };
            if (entry.terminal)
                all.insert(all.end(), { programs / "Terminal", "-e" });
            all.insert(all.end(), command.begin(), command.end());
            if (pid_t const pid = Start(all); pid > 0)
                others.push_back(pid);
        }
    }

    // After an update of Vitre32, which may want more from the ISO. The next session
    // gets that, as nobody wants to wait for it now.
    if (!std::getenv("VITRE_NESTED")) {
        if (pid_t const pid = Start({ "/bin/sh", "-c", "sleep 20; exec nice -n 19 \"$1\" --update", "sh", programs / "ImportWindows" }); pid > 0)
            others.push_back(pid);
    }

    while (!s_stop && running > 0) {
        int status = 0;
        pid_t const pid = ::waitpid(-1, &status, 0);
        if (pid < 0)
            continue;
        std::erase(others, pid);
        for (auto& component : components) {
            if (component.pid != pid)
                continue;
            component.pid = -1;
            running -= component.isSession;
            if (s_stop)
                break;
            // Give up on a component that keeps failing right away.
            component.failures = Clock::now() - component.started < std::chrono::seconds(10) ? component.failures + 1 : 1;
            if (component.failures >= 5 && !component.isVital) {
                Log(LogLevel::Error, s_name, component.program + " failed five times in a row, giving up");
                break;
            }
            Log(LogLevel::Warning, s_name, component.program + " ended, restarting it");
            ::usleep(component.failures >= 5 ? 2000000 : 200000);
            start(component);
        }
    }

    for (auto const& component : components) {
        if (component.pid > 0)
            ::kill(component.pid, SIGTERM);
    }
    for (pid_t const pid : others)
        ::kill(pid, SIGTERM);
    activation.Restore();
    // It gives Wine's programs their old look back, which takes a moment.
    for (auto const& component : components) {
        for (int i = 0; component.program == "WineStyle" && component.pid > 0 && i < 150 && ::waitpid(component.pid, nullptr, WNOHANG) == 0; ++i)
            ::usleep(100000);
    }
    if (std::error_code ec; !std::getenv("VITRE_NESTED") && fs::exists(programs / "Portal", ec))
        ::waitpid(Start({ programs / "Portal", "--release" }), nullptr, 0);
    // Ending here ends the compositor, so a session without a taskbar doesn't
    // leave the user stuck.
    return s_stop ? 0 : 1;
}

}

int main(int argc, char** argv)
{
    std::vector<std::string> const arguments(argv + 1, argv + argc);
    if (arguments == std::vector<std::string> { "--components" })
        return RunComponents(argv[0]);
    // For RebuildQtParts
    if (arguments == std::vector<std::string> { "--look-at-qt" }) {
        auto const state = QtParts::Look();
        if (state.qtVersion.empty())
            return 1;
        std::cout << state.qtVersion << (state.isReady ? " ready\n" : " missing\n");
        return 0;
    }
    if (!arguments.empty() && arguments[0] == "--help") {
        std::cout << "Usage: SessionManager [WindowServer options]\n\nStarts the Vitre32 desktop.\n";
        return 0;
    }
    return StartSession(argv[0], arguments);
}

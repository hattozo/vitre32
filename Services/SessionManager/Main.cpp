// SPDX-License-Identifier: BSD-2-Clause
// Starts a Serene session. It runs in up to three steps, each replacing or
// starting the next one:
//
//   SessionManager                    sets up the environment
//   dbus-run-session SessionManager   only if there is no message bus yet
//   WindowServer -- SessionManager --components
//                                     keeps the taskbar and so on running
#include <LibSereneCore/Log.h>
#include <LibSereneCore/XdgPaths.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using namespace Serene;

namespace {

constexpr char const* s_name = "SessionManager";

// The directory with Serene's programs: next to this one, or where they are
// installed.
fs::path ProgramDir(char const* self)
{
    std::error_code ec;
    if (std::strchr(self, '/')) {
        auto const dir = fs::canonical(self, ec).parent_path();
        if (!ec && fs::exists(dir / "WindowServer", ec))
            return dir;
    }
    return SERENE_LIBEXEC_DIR;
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
    auto const path = "/tmp/serene-runtime-" + std::to_string(::getuid());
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
    auto const* state = std::getenv("XDG_STATE_HOME");
    auto const dir = (state && state[0] == '/' ? fs::path(state) : XdgPaths::Home() / ".local/state") / "Serene";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir / "Session.log";
}

int StartSession(char const* self, std::vector<std::string> const& serverOptions)
{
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
        std::cout << "Starting Serene. Messages go to " << log.string() << std::endl;
        if (int const fd = ::open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600); fd >= 0) {
            ::dup2(fd, STDOUT_FILENO);
            ::dup2(fd, STDERR_FILENO);
            ::close(fd);
        }
        ::setenv("XDG_SESSION_TYPE", "wayland", 1);
    }

    std::vector<std::string> command { programs / "WindowServer" };
    command.insert(command.end(), serverOptions.begin(), serverOptions.end());
    command.insert(command.end(), { "--", programs / "SessionManager", "--components" });
    if (nested)
        ::setenv("SERENE_NESTED", "1", 1);
    Execute(command);
}

struct Component {
    std::string program;
    pid_t pid { -1 };
    int failures { 0 };
    std::chrono::steady_clock::time_point started {};
};

volatile std::sig_atomic_t s_stop = 0;

int RunComponents(char const* self)
{
    auto const programs = ProgramDir(self);
    ::setenv("XDG_CURRENT_DESKTOP", "Serene", 1);
    ::setenv("QT_QPA_PLATFORM", "wayland;xcb", 1);
    ::setenv("QT_QPA_PLATFORMTHEME", "serene", 1);
    ::setenv("GDK_BACKEND", "wayland,x11", 1);
    ::setenv("MOZ_ENABLE_WAYLAND", "1", 1);
    ::setenv("ELECTRON_OZONE_PLATFORM_HINT", "auto", 0);
    // Some distributions make Qt log to the journal instead of our file.
    ::setenv("QT_FORCE_STDERR_LOGGING", "1", 0);
    std::string plugins = SERENE_QT_PLUGIN_INSTALL_DIR;
    if (auto const* existing = std::getenv("QT_PLUGIN_PATH"))
        plugins = std::string(existing) + ':' + plugins;
    ::setenv("QT_PLUGIN_PATH", plugins.c_str(), 1);

    // Programs that the message bus starts need these too. A nested session
    // shares the bus with the desktop around it, which must keep its own.
    if (!std::getenv("SERENE_NESTED") && IsInstalled("dbus-update-activation-environment")) {
        pid_t const pid = Start({ "dbus-update-activation-environment", "WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP",
            "QT_QPA_PLATFORM", "QT_QPA_PLATFORMTHEME", "QT_PLUGIN_PATH" });
        ::waitpid(pid, nullptr, 0);
    }

    struct sigaction action {};
    action.sa_handler = [](int) { s_stop = 1; };
    ::sigaction(SIGTERM, &action, nullptr); // without SA_RESTART, to interrupt waitpid()
    ::sigaction(SIGINT, &action, nullptr);
    ::sigaction(SIGHUP, &action, nullptr);

    std::vector<Component> components { { .program = "Desktop" }, { .program = "Taskbar" } };
    using Clock = std::chrono::steady_clock;
    int running = 0;
    auto const start = [&](Component& component) {
        component.pid = Start({ programs / component.program });
        component.started = Clock::now();
        running += component.pid > 0;
    };
    for (auto& component : components)
        start(component);

    while (!s_stop && running > 0) {
        int status = 0;
        pid_t const pid = ::waitpid(-1, &status, 0);
        if (pid < 0)
            continue;
        for (auto& component : components) {
            if (component.pid != pid)
                continue;
            component.pid = -1;
            --running;
            if (s_stop)
                break;
            // Give up on a component that keeps failing right away.
            component.failures = Clock::now() - component.started < std::chrono::seconds(10) ? component.failures + 1 : 1;
            if (component.failures >= 5) {
                Log(LogLevel::Error, s_name, component.program + " failed five times in a row, giving up");
                break;
            }
            Log(LogLevel::Warning, s_name, component.program + " ended, restarting it");
            ::usleep(200000);
            start(component);
        }
    }

    for (auto const& component : components) {
        if (component.pid > 0)
            ::kill(component.pid, SIGTERM);
    }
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
    if (!arguments.empty() && arguments[0] == "--help") {
        std::cout << "Usage: SessionManager [WindowServer options]\n\nStarts the Serene desktop.\n";
        return 0;
    }
    return StartSession(argv[0], arguments);
}

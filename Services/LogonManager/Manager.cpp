// SPDX-License-Identifier: BSD-2-Clause
#include "Manager.h"
#include "Console.h"

#include <LibVitreCore/BootControl.h>

#include <cerrno>
#include <cstdarg>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <pwd.h>
#include <shadow.h>
#include <sys/file.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <iterator>
#include <ranges>
#include <utility>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace Vitre::Logon {

static constexpr char s_service[] = "vitre32-logon";
static constexpr char s_loginService[] = "vitre32-greeter";
static constexpr auto s_shortLife = 10s;
static constexpr int s_mostFailures = 5;
static constexpr auto s_patience = 30s; // with a login screen that should end: it says "Welcome" first, and maybe more

[[gnu::format(printf, 1, 2)]] static void Log(char const* format, ...)
{
    std::fputs("LogonManager: ", stderr);
    va_list values;
    va_start(values, format);
    std::vfprintf(stderr, format, values);
    va_end(values);
    std::fputc('\n', stderr);
}

static void Close(int& fd)
{
    if (fd >= 0)
        ::close(fd);
    fd = -1;
}

static uid_t PeerOf(int socket)
{
    ucred peer {};
    socklen_t size = sizeof peer;
    return ::getsockopt(socket, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 ? peer.uid : uid_t(-1);
}

Manager::Process Manager::StartWorker()
{
    int sockets[2];
    if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sockets) != 0) {
        Log("socketpair: %s", std::strerror(errno));
        return {};
    }
    // Nothing between fork() and exec() may need memory.
    std::vector<char const*> arguments { "LogonManager", "--worker" };
    if (!m_options.test.empty())
        arguments.insert(arguments.end(), { "--test", m_options.test.c_str() });
    arguments.push_back(nullptr);
    pid_t const id = ::fork();
    if (id == 0) {
        sigset_t none;
        ::sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        // dup2() to the same number would leave it to be closed.
        if (sockets[1] == 3 ? ::fcntl(3, F_SETFD, 0) == 0 : ::dup2(sockets[1], 3) == 3)
            ::execv(m_options.program.c_str(), const_cast<char**>(arguments.data()));
        ::_exit(127);
    }
    ::close(sockets[1]);
    if (id < 0) {
        Log("fork: %s", std::strerror(errno));
        ::close(sockets[0]);
        return {};
    }
    ::fcntl(sockets[0], F_SETFL, O_NONBLOCK);
    return { id, sockets[0] };
}

// Sessions that began before this program did, as it was started again
bool Manager::FindForeign()
{
    std::error_code ec;
    for (fs::directory_iterator it(m_options.directory, ec), end; !ec && it != end; it.increment(ec)) {
        auto const name = it->path().filename().string();
        if (!name.starts_with("console-"))
            continue;
        int lock = ::open(it->path().c_str(), O_RDWR | O_CLOEXEC | O_NOFOLLOW);
        if (lock < 0)
            continue;
        if (::flock(lock, LOCK_EX | LOCK_NB) == 0) {
            ::close(lock);
            ::unlink(it->path().c_str());
            continue;
        }
        Place place;
        place.console = std::atoi(name.c_str() + 8);
        place.shows = Place::Shows::Session;
        place.foreign = lock;
        std::ifstream file(it->path());
        std::string kind;
        pid_t worker = 0;
        file >> kind >> place.user >> worker;
        Log("console %d has a %s already", place.console, kind == "greeter" ? "login screen" : "session");
        // One that nobody answers any more is of no use, and a new one takes its place.
        if (kind == "greeter" && worker > 1)
            ::kill(worker, SIGTERM);
        m_places.push_back(place);
    }
    return !m_places.empty();
}

// Whom an administrator lets log on without a password when the computer starts. As in
// Windows, that is only once: whoever logs off comes to the login screen.
std::string Manager::AutomaticUser() const
{
    auto const began = m_options.directory + "/began"; // in memory, so until the next start
    int const mark = ::open(began.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (mark < 0)
        return {};
    ::close(mark);
    auto const path = m_options.test.empty() ? std::string("/var/lib/Vitre32/AutoLogon") : m_options.test + "/autologon";
    int const file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    struct stat status {};
    char text[256];
    ssize_t size = -1;
    if (file >= 0) {
        // Only root may have written it.
        if (::fstat(file, &status) == 0 && S_ISREG(status.st_mode) && status.st_uid == ::geteuid() && !(status.st_mode & (S_IWGRP | S_IWOTH)))
            size = ::read(file, text, sizeof text);
        ::close(file);
    }
    std::string name(text, std::size_t(std::max<ssize_t>(0, size)));
    name.resize(std::min(name.size(), name.find('\n')));
    return name;
}

bool Manager::ShowLoginScreen(Place& place)
{
    place.shows = Place::Shows::LoginScreen;
    place.since = Clock::now();
    place.deadline = {};
    place.start.clear();
    auto const path = m_options.directory + "/login-" + std::to_string(place.console);
    if (place.listener < 0) {
        place.listener = Listen(path, 0600);
        if (place.listener < 0 || (m_options.test.empty() && ::chown(path.c_str(), m_loginUser, m_loginGroup) != 0)) {
            Log("%s: %s", path.c_str(), std::strerror(errno));
            return false;
        }
    }
    place.process = StartWorker();
    if (!place.process)
        return false;
    bool const isAlone = m_places.size() == 1;
    Send(place.process.socket, { "open", "greeter", s_loginService, m_options.user, std::to_string(place.console), m_options.directory + "/console-" + std::to_string(place.console) });
    Message start { "start", isAlone ? "1" : "2", m_options.loginScreen };
    if (!isAlone)
        start.push_back("--second");
    start.insert(start.end(), { "VITRE_LOGON_SOCKET=" + path, "XDG_SESSION_TYPE=wayland" });
    place.automatic = std::exchange(m_automatic, {});
    if (!place.automatic.empty())
        start.push_back("VITRE_AUTO_LOGON=" + place.automatic);
    if (std::exchange(m_hadBootScreen, false))
        start.push_back("VITRE_HAD_BOOT_SCREEN=1");
    Send(place.process.socket, start);
    if (m_options.test.empty() && !Console::Activate(place.console))
        Log("console %d does not come to the front", place.console);
    return true;
}

bool Manager::IsConsoleUsed(int console) const
{
    return std::ranges::any_of(m_places, [&](auto const& place) { return place.console == console; });
}

void Manager::ShowAnotherOne()
{
    // It may be there already.
    auto const there = std::ranges::find_if(m_places, [](auto const& place) { return place.shows == Place::Shows::LoginScreen && place.start.empty(); });
    if (there != m_places.end()) {
        if (m_options.test.empty())
            Console::Activate(there->console);
        return;
    }
    Place place;
    if (m_options.test.empty()) {
        place.console = Console::FindFree();
    } else {
        for (place.console = 8; IsConsoleUsed(place.console); ++place.console) { }
    }
    if (place.console == 0 || IsConsoleUsed(place.console)) {
        Log("no console is free");
        return;
    }
    m_places.push_back(place);
    if (!ShowLoginScreen(m_places.back()))
        Forget(std::prev(m_places.end()));
}

void Manager::EndAttempt(Place& place)
{
    // It ends once it sees that nobody is there, or after the pause that PAM makes
    // when a password was wrong. Reap() doesn't need to know it.
    Close(place.attempt.socket);
    place.attempt = {};
    place.isReady = false;
}

void Manager::EndLoginScreen(Place& place)
{
    Close(place.client);
    Close(place.listener);
    ::unlink((m_options.directory + "/login-" + std::to_string(place.console)).c_str());
}

// The login screen chooses what the session gets, but only this much of it.
static bool IsAllowed(std::string const& variable)
{
    return variable.starts_with("XDG_SESSION_TYPE=") || variable.starts_with("XDG_SESSION_DESKTOP=") || variable.starts_with("XDG_CURRENT_DESKTOP=") || variable.starts_with("DESKTOP_SESSION=");
}

static bool HasNoPassword(std::string const& user, std::string const& test)
{
    if (!test.empty())
        return ::access((test + "/blank-" + user).c_str(), F_OK) == 0;
    auto const* entry = ::getspnam(user.c_str());
    return entry && entry->sp_pwdp && !*entry->sp_pwdp;
}

// False if it has gone
bool Manager::HandleClient(Place& place)
{
    bool isOpen = true;
    auto message = Receive(place.client, &isOpen);
    if (!message)
        return isOpen;
    if (message->empty())
        return false;
    auto const& what = message->front();
    auto const fail = [&](char const* why) { Send(place.client, { "failed", why }); };
    bool const isAutomatic = what == "automatic";
    if (what == "blank" && message->size() == 2) {
        // Such an account needs no field for a password, as the login screen can't know.
        Send(place.client, { "blank", message->back(), HasNoPassword(message->back(), m_options.test) ? "yes" : "no" });
    } else if ((what == "login" && message->size() == 2) || isAutomatic) {
        auto const user = isAutomatic ? place.automatic : message->back();
        place.automatic.clear();
        if (user.empty()) {
            fail("nobody logs on automatically");
            return true;
        }
        if (!place.start.empty())
            return true;
        EndAttempt(place);
        place.attempt = StartWorker();
        if (!place.attempt)
            fail("no process could be started");
        else
            Send(place.attempt.socket, { "open", isAutomatic ? "automatic" : "user", s_service, user, std::to_string(place.console), m_options.directory + "/console-" + std::to_string(place.console) });
    } else if (what == "answer" && message->size() == 2) {
        // Only while it is asked for something: afterwards, "start" is what counts.
        if (place.attempt && !place.isReady)
            Send(place.attempt.socket, *message);
        Wipe(message->back());
    } else if (what == "cancel") {
        if (place.start.empty())
            EndAttempt(place);
        Send(place.client, { "cancelled" });
    } else if (what == "start") {
        int const count = message->size() >= 3 ? std::atoi((*message)[1].c_str()) : 0;
        if (!place.attempt || !place.isReady || !place.start.empty() || count < 1 || std::size_t(count) + 2 > message->size()) {
            fail("nobody has logged on");
            return true;
        }
        Message start(message->begin(), message->begin() + 2 + count);
        std::ranges::copy_if(message->begin() + 2 + count, message->end(), std::back_inserter(start), IsAllowed);
        place.start = std::move(start);
        place.deadline = Clock::now() + s_patience;
        Send(place.client, { "started" });
    }
    return true;
}

void Manager::HandleAttempt(Place& place, Message const& message)
{
    if (message.empty())
        return;
    if (message.front() == "ready")
        place.isReady = true;
    Send(place.client, message);
    // It ends by itself, but then nothing more is to be said about it.
    if (message.front() == "refused" || message.front() == "failed")
        EndAttempt(place);
}

// Only whoever sits at the computer may ask for another login screen.
void Manager::HandleSwitch()
{
    int client = ::accept4(m_switch, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (client < 0)
        return;
    auto const user = PeerOf(client);
    bool isAllowed = !m_options.test.empty();
    if (!isAllowed) {
        int const active = Console::Active();
        auto const place = std::ranges::find_if(m_places, [&](auto const& each) { return each.console == active; });
        struct stat terminal {};
        if (place != m_places.end())
            isAllowed = place->shows == Place::Shows::Session && place->user == user;
        else // somebody who has logged on in a text console
            isAllowed = active > 0 && ::stat(("/dev/tty" + std::to_string(active)).c_str(), &terminal) == 0 && terminal.st_uid == user;
    }
    Send(client, { isAllowed ? "yes" : "no" });
    ::close(client);
    if (isAllowed)
        ShowAnotherOne();
    else
        Log("user %u may not switch users now", unsigned(user));
}

void Manager::Forget(Places::iterator place)
{
    EndAttempt(*place);
    EndLoginScreen(*place);
    Close(place->process.socket);
    Close(place->foreign);
    ::unlink((m_options.directory + "/console-" + std::to_string(place->console)).c_str());
    int const console = place->console;
    m_places.erase(place);
    if (!m_options.test.empty())
        return;
    // Someone has to be in front: a login screen, or else whoever came last.
    if (Console::Active() == console && !m_places.empty()) {
        auto next = std::ranges::find_if(m_places, [](auto const& each) { return each.shows == Place::Shows::LoginScreen; });
        if (next == m_places.end())
            next = std::prev(m_places.end());
        Console::Activate(next->console);
    }
    Console::Release(console);
}

// The attempt has ended by itself, without a word if it has crashed.
void Manager::AttemptEnded(Place& place)
{
    Close(place.attempt.socket);
    place.attempt = {};
    place.isReady = false;
    Send(place.client, { "failed", "the check of the password ended without a result" });
}

// What a place showed has ended. False if there is no point in going on.
bool Manager::PlaceEnded(Places::iterator place)
{
    Close(place->process.socket);
    place->process = {};
    Close(place->foreign);
    bool const wasLoginScreen = place->shows == Place::Shows::LoginScreen;
    if (wasLoginScreen) {
        Close(place->client);
        if (!place->start.empty() && place->attempt) {
            // Its console is free for whoever has logged on.
            EndLoginScreen(*place);
            place->process = std::exchange(place->attempt, {});
            place->isReady = false;
            place->shows = Place::Shows::Session;
            place->failures = 0;
            place->since = Clock::now();
            Send(place->process.socket, std::exchange(place->start, {}));
            return true;
        }
        EndAttempt(*place);
        place->start.clear();
        // Somebody went back to a session that is still there, or it does not work.
        if (m_places.size() > 1) {
            Forget(place);
            return true;
        }
        place->failures = Clock::now() - place->since < s_shortLife ? place->failures + 1 : 1;
        Log("the login screen has ended (%d)", place->failures);
        if (place->failures >= s_mostFailures) {
            m_hasFailed = true;
            return false;
        }
        place->shows = Place::Shows::Nothing;
        place->deadline = Clock::now() + 1s;
        return true;
    }
    // A session. If others are there, the login screen only comes to where somebody looks.
    bool const isInFront = !m_options.test.empty() || Console::Active() == place->console;
    bool const hasLoginScreen = std::ranges::any_of(m_places, [](auto const& each) { return each.shows == Place::Shows::LoginScreen; });
    if (m_places.size() > 1 && (hasLoginScreen || !isInFront)) {
        Forget(place);
        return true;
    }
    if (!ShowLoginScreen(*place)) {
        place->shows = Place::Shows::Nothing;
        place->deadline = Clock::now() + 1s;
    }
    return true;
}

void Manager::Reap()
{
    int status = 0;
    for (pid_t id = 0; (id = ::waitpid(-1, &status, WNOHANG)) > 0;) {
        for (auto place = m_places.begin(); place != m_places.end(); ++place) {
            if (place->attempt.id == id) {
                // Its last words
                while (place->attempt) {
                    auto const message = Receive(place->attempt.socket);
                    if (!message)
                        break;
                    HandleAttempt(*place, *message);
                }
                if (place->attempt)
                    AttemptEnded(*place);
                break;
            }
            if (place->process.id == id) {
                if (!PlaceEnded(place))
                    return;
                break;
            }
        }
    }
}

int Manager::NextTimeout() const
{
    auto next = Clock::time_point::max();
    for (auto const& place : m_places) {
        if (place.foreign >= 0)
            next = std::min(next, Clock::now() + 1s);
        if (place.deadline != Clock::time_point {})
            next = std::min(next, place.deadline);
    }
    if (next == Clock::time_point::max())
        return -1;
    return int(std::max<std::int64_t>(0, std::chrono::ceil<std::chrono::milliseconds>(next - Clock::now()).count()));
}

bool Manager::CheckTimes()
{
    for (auto place = m_places.begin(); place != m_places.end();) {
        auto const next = std::next(place);
        if (place->foreign >= 0 && ::flock(place->foreign, LOCK_EX | LOCK_NB) == 0) {
            if (!PlaceEnded(place))
                return false;
        } else if (place->deadline != Clock::time_point {} && Clock::now() >= place->deadline) {
            place->deadline = {};
            if (place->shows == Place::Shows::Nothing) {
                if (!ShowLoginScreen(*place)) {
                    place->shows = Place::Shows::Nothing;
                    if (++place->failures >= s_mostFailures) {
                        m_hasFailed = true;
                        return false;
                    }
                    place->deadline = Clock::now() + 1s;
                }
            } else if (place->shows == Place::Shows::LoginScreen) {
                Log("the login screen does not end by itself");
                Send(place->process.socket, { "stop" });
            }
        }
        place = next;
    }
    return !m_hasFailed;
}

void Manager::Stop()
{
    for (auto& place : m_places) {
        EndAttempt(place);
        if (place.process)
            Send(place.process.socket, { "stop" });
    }
    // The workers use force after a while.
    for (auto const end = Clock::now() + 20s; Clock::now() < end && std::ranges::any_of(m_places, [](auto const& place) { return bool(place.process); });) {
        for (auto& place : m_places) {
            if (place.process && ::waitpid(place.process.id, nullptr, WNOHANG) != 0)
                place.process = {};
        }
        ::usleep(20000);
    }
    for (auto& place : m_places)
        EndLoginScreen(place);
}

int Manager::Run()
{
    if (m_options.test.empty()) {
        auto const* user = ::getpwnam(m_options.user.c_str());
        if (!user || user->pw_uid == 0) {
            Log("there is no user %s for the login screen", m_options.user.c_str());
            return 1;
        }
        m_loginUser = user->pw_uid;
        m_loginGroup = user->pw_gid;
    } else {
        m_loginUser = ::getuid();
    }
    ::umask(022);
    if (::mkdir(m_options.directory.c_str(), 0755) != 0 && errno != EEXIST) {
        Log("%s: %s", m_options.directory.c_str(), std::strerror(errno));
        return 1;
    }
    ::signal(SIGPIPE, SIG_IGN);
    sigset_t signals;
    ::sigemptyset(&signals);
    for (int const signal : { SIGCHLD, SIGTERM, SIGINT })
        ::sigaddset(&signals, signal);
    ::sigprocmask(SIG_BLOCK, &signals, nullptr);
    m_signals = ::signalfd(-1, &signals, SFD_CLOEXEC | SFD_NONBLOCK);
    ::unlink((m_options.directory + "/failed").c_str());
    m_switch = Listen(m_options.directory + "/switch", 0666);
    if (m_signals < 0 || m_switch < 0) {
        Log("cannot begin: %s", std::strerror(errno));
        return 1;
    }

    if (m_options.test.empty()) {
        // The driver of the graphics card may still be on its way.
        for (int tries = 0; tries < 100 && ::access("/dev/dri/card0", F_OK) != 0 && ::access("/dev/dri/card1", F_OK) != 0; ++tries)
            ::usleep(100000);
        m_hadBootScreen = BootControl::Tell("leave");
    }
    // Also asked if a session is there, or whoever leaves that would be logged on again
    m_automatic = AutomaticUser();
    if (FindForeign()) {
        m_automatic.clear();
    } else {
        // The first console is that of the login screen, as text consoles come after it.
        m_places.emplace_back().console = 1;
        if (!ShowLoginScreen(m_places.back())) {
            m_places.back().shows = Place::Shows::Nothing;
            m_places.back().deadline = Clock::now() + 1s;
        }
    }

    bool isStopping = false;
    while (!isStopping && !m_hasFailed) {
        std::vector<pollfd> sources { { m_signals, POLLIN, 0 }, { m_switch, POLLIN, 0 } };
        for (auto const& place : m_places) {
            // Never more than one login screen on a console
            if (place.listener >= 0 && place.client < 0)
                sources.push_back({ place.listener, POLLIN, 0 });
            for (int const socket : { place.client, place.attempt.socket, place.process.socket }) {
                if (socket >= 0)
                    sources.push_back({ socket, POLLIN, 0 });
            }
        }
        if (::poll(sources.data(), sources.size(), NextTimeout()) < 0 && errno != EINTR)
            break;
        auto const isWaiting = [&](int fd) {
            return fd >= 0 && std::ranges::any_of(sources, [&](auto const& source) { return source.fd == fd && source.revents; });
        };
        for (auto& place : m_places) {
            if (isWaiting(place.attempt.socket)) {
                // Its end is a matter for Reap().
                bool isOpen = true;
                if (auto const message = Receive(place.attempt.socket, &isOpen))
                    HandleAttempt(place, *message);
                else if (!isOpen)
                    ::close(std::exchange(place.attempt.socket, -1));
            }
            if (isWaiting(place.client) && !HandleClient(place)) {
                Close(place.client);
                if (place.start.empty())
                    EndAttempt(place);
            }
            if (place.client < 0 && isWaiting(place.listener)) {
                place.client = ::accept4(place.listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
                if (place.client >= 0 && PeerOf(place.client) != m_loginUser)
                    Close(place.client);
            }
            if (isWaiting(place.process.socket)) {
                bool isOpen = true;
                auto const message = Receive(place.process.socket, &isOpen);
                if (!message && !isOpen)
                    Close(place.process.socket);
                else if (message && message->size() == 2 && message->front() == "opened" && place.shows == Place::Shows::Session)
                    place.user = uid_t(std::strtoul(message->back().c_str(), nullptr, 10));
                else if (message && message->size() == 2 && message->front() == "failed")
                    Log("console %d: %s", place.console, message->back().c_str());
            }
        }
        if (isWaiting(m_signals)) {
            signalfd_siginfo info {};
            while (::read(m_signals, &info, sizeof info) == sizeof info)
                isStopping = isStopping || info.ssi_signo != SIGCHLD;
            if (!isStopping)
                Reap();
        }
        if (!isStopping && isWaiting(m_switch))
            HandleSwitch();
        if (!isStopping && !m_hasFailed)
            CheckTimes();
    }
    if (m_hasFailed) {
        // systemd then opens a text console there, see the unit.
        Log("the login screen does not work. A text console takes its place.");
        for (auto const& place : m_places) {
            if (m_options.test.empty())
                Console::ShowText(place.console);
        }
        // KeepScreen then gives the console its screen back.
        std::ofstream(m_options.directory + "/failed") << "\n";
    }
    Stop();
    ::unlink((m_options.directory + "/switch").c_str());
    return m_hasFailed ? GaveUp : 0;
}

}

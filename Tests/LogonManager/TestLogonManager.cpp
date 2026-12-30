// SPDX-License-Identifier: BSD-2-Clause
// The real LogonManager without root, with services of PAM that only know the password
// "secret" and never ask those of the computer. Its login screens are a script, for which
// the test speaks.
#include <TestHarness.h>

#include <LibVitreCore/LogonMessage.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <poll.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

namespace fs = std::filesystem;
using namespace Vitre;
using Logon::Message;

namespace {

bool WaitFor(std::function<bool()> const& condition)
{
    for (auto const end = std::chrono::steady_clock::now() + std::chrono::seconds(8); std::chrono::steady_clock::now() < end; ::usleep(5000)) {
        if (condition())
            return true;
    }
    return condition();
}

class Computer {
public:
    fs::path const directory;

    Computer()
        : directory(Make())
    {
        fs::create_directories(directory / "pam.d");
        auto const in = "D='" + directory.string() + "'\n";
        // pam_exec asks for the password itself, and is also there for the credentials.
        Script("check", in + "[ \"$PAM_TYPE\" = auth ] || exit 0\n[ \"$(cat | tr -d '\\0')\" = secret ]");
        Script("account", in + "[ ! -e \"$D/expired\" ]");
        Script("session", in + "echo \"$PAM_TYPE $PAM_USER $PAM_TTY\" >>\"$D/sessions\"");
        Script("login", in + "echo \"$XDG_VTNR $XDG_SESSION_CLASS $*\" >>\"$D/screens\"\n[ ! -e \"$D/broken\" ] || exit 1\n"
                             "while [ ! -e \"$D/leave-$XDG_VTNR\" ]; do sleep 0.02; done\nrm \"$D/leave-$XDG_VTNR\"");
        Script("desktop", in + "{ echo \"$*\"; env; } >\"$D/desktop-$XDG_VTNR.new\"; mv \"$D/desktop-$XDG_VTNR.new\" \"$D/desktop-$XDG_VTNR\"\n"
                               "trap 'echo >\"$D/ended-$XDG_VTNR\"; exit 0' TERM\nwhile [ ! -e \"$D/end-$XDG_VTNR\" ]; do sleep 0.02; done\nrm \"$D/end-$XDG_VTNR\" \"$D/desktop-$XDG_VTNR\"");
        auto const d = directory.string();
        std::ofstream(directory / "pam.d/vitre32-logon") << "auth [success=1 default=ignore] pam_exec.so expose_authtok quiet " << d << "/check\nauth requisite pam_deny.so\nauth required pam_permit.so\naccount [success=1 default=ignore] pam_exec.so quiet " << d
                                                         << "/account\naccount requisite pam_deny.so\naccount required pam_permit.so\nsession required pam_exec.so quiet " << d << "/session\n";
        std::ofstream(directory / "pam.d/vitre32-greeter") << "auth required pam_permit.so\naccount required pam_permit.so\nsession required pam_permit.so\n";
        Start();
    }
    ~Computer()
    {
        Stop(SIGTERM);
        std::error_code ec;
        fs::remove_all(directory, ec);
    }

    void Start()
    {
        m_manager = ::fork();
        if (m_manager == 0) {
            ::execl(VITRE_LOGON_MANAGER, "LogonManager", "--test", directory.c_str(), "--login-screen", (directory / "login").c_str(), nullptr);
            ::_exit(127);
        }
    }
    int Stop(int signal)
    {
        if (m_manager <= 0)
            return -1;
        if (signal)
            ::kill(m_manager, signal);
        int status = 0;
        ::waitpid(m_manager, &status, 0);
        m_manager = -1;
        return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    }

    bool Has(std::string const& name) const { return fs::exists(directory / name); }
    void Touch(std::string const& name) const { std::ofstream(directory / name) << "\n"; }
    std::string Text(std::string const& name) const
    {
        std::ostringstream text;
        text << std::ifstream(directory / name).rdbuf();
        return text.str();
    }

private:
    static fs::path Make()
    {
        auto path = (fs::temp_directory_path() / "vitre32-logon-XXXXXX").string();
        return ::mkdtemp(path.data());
    }
    void Script(char const* name, std::string const& text) const
    {
        std::ofstream(directory / name) << "#!/bin/sh\n" << text << "\n";
        fs::permissions(directory / name, fs::perms::owner_all);
    }

    pid_t m_manager { -1 };
};

// Speaks for a login screen.
class Screen {
public:
    Screen(Computer const& computer, int console)
    {
        auto const path = (computer.directory / "run/login-").string() + std::to_string(console);
        WaitFor([&] { return (m_socket = Logon::Connect(path)) >= 0; });
    }
    ~Screen() { ::close(m_socket); }

    void Say(Message const& message) { Logon::Send(m_socket, message); }
    Message Hear()
    {
        pollfd source { m_socket, POLLIN, 0 };
        if (::poll(&source, 1, 8000) <= 0)
            return { "nothing" };
        return Logon::Receive(m_socket).value_or(Message { "gone" });
    }
    bool HearsNothing()
    {
        pollfd source { m_socket, POLLIN, 0 };
        return ::poll(&source, 1, 200) == 0;
    }
    bool LogIn(char const* password)
    {
        Say({ "login", "someone" });
        auto const question = Hear();
        if (question.size() != 3 || question[0] != "ask" || question[1] != "secret")
            return false;
        Say({ "answer", password });
        return Hear() == Message { "ready" };
    }

    int m_socket { -1 };
};

bool StartDesktop(Computer const& computer, int console)
{
    Screen screen(computer, console);
    if (!screen.LogIn("secret"))
        return false;
    screen.Say({ "start", "3", (computer.directory / "desktop").string(), "two words", "$HOME", "XDG_CURRENT_DESKTOP=Vitre32:KDE", "LD_PRELOAD=/evil.so", "PATH=/evil" });
    if (screen.Hear() != Message { "started" } || computer.Has("desktop-" + std::to_string(console)))
        return false;
    computer.Touch("leave-" + std::to_string(console));
    return WaitFor([&] { return computer.Has("desktop-" + std::to_string(console)); });
}

}

TEST(MessagesKeepTheirParts)
{
    int sockets[2];
    CHECK(::socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sockets) == 0);
    Message const message { "answer", "", "with\nlines and \xc3\xa4" };
    CHECK(Logon::Send(sockets[0], message) && Logon::Receive(sockets[1]) == message);
    CHECK(!Logon::Send(sockets[0], {}) && !Logon::Send(sockets[0], { std::string("a\0b", 3) }) && !Logon::Send(sockets[0], { std::string(Logon::LongestMessage, 'x') }));
    // Without the zero at the end, or too long
    CHECK(::send(sockets[0], "abc", 3, 0) == 3 && Logon::Receive(sockets[1]) == Message {});
    std::string const large(Logon::LongestMessage + 10, '\0');
    CHECK(::send(sockets[0], large.data(), large.size(), 0) == ssize_t(large.size()) && Logon::Receive(sockets[1]) == Message {});
    ::close(sockets[0]);
    bool isOpen = true;
    CHECK(!Logon::Receive(sockets[1], &isOpen) && !isOpen);
    ::close(sockets[1]);
}

TEST(StartsTheSessionOfWhoeverLogsOn)
{
    Computer computer;
    CHECK(StartDesktop(computer, 1));
    auto const seen = computer.Text("desktop-1");
    CHECK(seen.starts_with("two words $HOME\n"));
    CHECK(seen.find("XDG_CURRENT_DESKTOP=Vitre32:KDE\n") != std::string::npos && seen.find("XDG_SESSION_CLASS=user\n") != std::string::npos);
    CHECK(seen.find("evil") == std::string::npos && seen.find("VITRE_LOGON_SOCKET") == std::string::npos && seen.find("secret") == std::string::npos);
    CHECK(computer.Text("sessions") == "open_session someone tty1\n");
    CHECK(computer.Text("screens") == "1 greeter \n");
    // Afterwards the login screen comes back.
    computer.Touch("end-1");
    CHECK(WaitFor([&] { return computer.Text("screens") == "1 greeter \n1 greeter \n"; }));
    CHECK(computer.Text("sessions") == "open_session someone tty1\nclose_session someone tty1\n");
    CHECK(StartDesktop(computer, 1));
    // And the end of the computer reaches the session.
    CHECK(computer.Stop(SIGTERM) == 0);
    CHECK(computer.Has("ended-1"));
    CHECK(!computer.Has("run/switch") && !computer.Has("run/login-1"));
}

// Only when the computer starts, only for whoever was named, and only once
TEST(LogsOnAutomatically)
{
    Computer computer;
    auto const begin = [&] {
        CHECK(WaitFor([&] { return computer.Has("screens"); }));
        CHECK(computer.Stop(SIGTERM) == 0);
        fs::remove(computer.directory / "screens");
        fs::remove(computer.directory / "run/began");
        computer.Start();
    };
    Message const start { "start", "1", (computer.directory / "desktop").string() };
    std::ofstream(computer.directory / "autologon") << "chosen\n";
    begin();
    {
        Screen screen(computer, 1);
        screen.Say({ "automatic" });
        CHECK(screen.Hear() == Message { "ready" });
        screen.Say(start);
        CHECK(screen.Hear() == Message { "started" });
        computer.Touch("leave-1");
    }
    CHECK(WaitFor([&] { return computer.Has("desktop-1"); }));
    CHECK(computer.Text("sessions") == "open_session chosen tty1\n");
    // Whoever logs off is asked for the password.
    computer.Touch("end-1");
    CHECK(WaitFor([&] { return computer.Text("screens") == "1 greeter \n1 greeter \n"; }));
    {
        Screen screen(computer, 1);
        screen.Say({ "automatic" });
        CHECK(screen.Hear().front() == "failed");
        CHECK(screen.LogIn("secret"));
    }
    // The same if the service is started again meanwhile
    CHECK(computer.Stop(SIGTERM) == 0);
    computer.Start();
    {
        Screen screen(computer, 1);
        screen.Say({ "automatic" });
        CHECK(screen.Hear().front() == "failed");
    }
    // A file that others can write counts for nothing.
    fs::permissions(computer.directory / "autologon", fs::perms::owner_all | fs::perms::others_write);
    begin();
    {
        Screen screen(computer, 1);
        screen.Say({ "automatic" });
        CHECK(screen.Hear().front() == "failed");
        // And who has no password is told.
        computer.Touch("blank-someone");
        screen.Say({ "blank", "someone" });
        CHECK(screen.Hear() == Message({ "blank", "someone", "yes" }));
        screen.Say({ "blank", "other" });
        CHECK(screen.Hear() == Message({ "blank", "other", "no" }));
    }
}

TEST(RefusesWrongPasswords)
{
    Computer computer;
    Screen screen(computer, 1);
    screen.Say({ "login", "someone" });
    CHECK(screen.Hear().front() == "ask");
    screen.Say({ "answer", "guess" });
    CHECK(screen.Hear() == Message { "refused" });
    // Nothing can be started without a password, nor before it was checked.
    Message const start { "start", "1", (computer.directory / "desktop").string() };
    screen.Say(start);
    CHECK(screen.Hear().front() == "failed");
    screen.Say({ "login", "someone" });
    CHECK(screen.Hear().front() == "ask");
    screen.Say(start);
    CHECK(screen.Hear().front() == "failed");
    screen.Say({ "cancel" });
    CHECK(screen.Hear() == Message { "cancelled" });
    // One that is not allowed any more
    computer.Touch("expired");
    screen.Say({ "login", "someone" });
    CHECK(screen.Hear().front() == "ask");
    screen.Say({ "answer", "secret" });
    CHECK(screen.Hear() == Message { "refused" });
    fs::remove(computer.directory / "expired");
    // Nonsense
    for (auto const& message : { Message { "start" }, Message { "start", "-1", "x" }, Message { "start", "99", "x" }, Message { "login" }, Message { "answer", "secret" }, Message { "opened", "0" }, Message { "" } })
        screen.Say(message);
    for (int i = 0; i < 3; ++i)
        CHECK(screen.Hear().front() == "failed");
    CHECK(screen.HearsNothing());
    CHECK(screen.LogIn("secret"));
    CHECK(!computer.Has("desktop-1") && !computer.Has("sessions"));
    // Who has logged on but then hangs up has no session.
    ::close(std::exchange(screen.m_socket, -1));
    computer.Touch("leave-1");
    CHECK(WaitFor([&] { return computer.Text("screens") == "1 greeter \n1 greeter \n"; }));
    CHECK(!computer.Has("desktop-1") && !computer.Has("sessions"));
}

TEST(SwitchesUsers)
{
    Computer computer;
    auto const ask = [&] {
        int const socket = Logon::Connect((computer.directory / "run/switch").string());
        auto const answer = Logon::Receive(socket);
        ::close(socket);
        return answer == Message { "yes" };
    };
    CHECK(StartDesktop(computer, 1));
    CHECK(ask());
    CHECK(WaitFor([&] { return computer.Text("screens") == "1 greeter \n8 greeter --second\n"; }));
    // Only one of them
    CHECK(ask());
    // Somebody goes back.
    computer.Touch("leave-8");
    CHECK(WaitFor([&] { return !computer.Has("run/login-8") && !computer.Has("leave-8"); }));
    CHECK(computer.Text("screens") == "1 greeter \n8 greeter --second\n");
    // And now somebody logs on there.
    CHECK(ask() && StartDesktop(computer, 8));
    CHECK(computer.Has("desktop-1") && computer.Has("desktop-8"));
    CHECK(ask() && WaitFor([&] { return computer.Has("run/login-9"); }));
    // One login screen is enough for all who log off.
    computer.Touch("end-1");
    CHECK(WaitFor([&] { return !computer.Has("run/console-1"); }));
    CHECK(!computer.Has("run/login-1") && computer.Has("desktop-8"));
    computer.Touch("end-8");
    CHECK(WaitFor([&] { return !computer.Has("run/console-8"); }));
    // The last one stays.
    computer.Touch("leave-9");
    CHECK(WaitFor([&] { return computer.Text("screens").ends_with("9 greeter --second\n9 greeter \n"); }));
}

TEST(SessionsSurviveIt)
{
    Computer computer;
    CHECK(StartDesktop(computer, 1));
    computer.Stop(SIGKILL);
    computer.Start();
    CHECK(WaitFor([&] { return computer.Has("run/switch"); }));
    ::usleep(300000);
    CHECK(computer.Has("desktop-1") && computer.Text("screens") == "1 greeter \n");
    // It knows when that session ends.
    computer.Touch("end-1");
    CHECK(WaitFor([&] { return computer.Text("screens") == "1 greeter \n1 greeter \n"; }));
    CHECK(computer.Text("sessions") == "open_session someone tty1\nclose_session someone tty1\n");
    CHECK(StartDesktop(computer, 1));
    computer.Touch("end-1");
    CHECK(WaitFor([&] { return !computer.Has("desktop-1"); }));
}

// A login screen has to be able to speak with it.
TEST(ReplacesAnOldLoginScreen)
{
    Computer computer;
    CHECK(WaitFor([&] { return computer.Text("screens") == "1 greeter \n"; }));
    ::usleep(200000);
    computer.Stop(SIGKILL);
    computer.Start();
    CHECK(WaitFor([&] { return computer.Text("screens") == "1 greeter \n1 greeter \n"; }));
    CHECK(StartDesktop(computer, 1));
    computer.Touch("end-1");
    CHECK(WaitFor([&] { return !computer.Has("desktop-1"); }));
}

// Then systemd opens a text console.
TEST(GivesUpIfNothingWorks)
{
    Computer computer;
    CHECK(WaitFor([&] { return computer.Has("run/login-1"); }));
    computer.Touch("broken");
    computer.Touch("leave-1");
    CHECK(computer.Stop(0) == 3 && computer.Has("run/failed"));
    auto const screens = computer.Text("screens");
    CHECK(std::ranges::count(screens, '\n') == 5);
}

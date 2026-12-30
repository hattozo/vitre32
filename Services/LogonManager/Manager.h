// SPDX-License-Identifier: BSD-2-Clause
#pragma once


#include <LibVitreCore/LogonMessage.h>

#include <chrono>
#include <list>
#include <string>
#include <sys/types.h>

namespace Vitre::Logon {

constexpr int GaveUp = 3; // the unit must not start it again

struct Options {
    std::string program;     // of this one, for its workers
    std::string loginScreen; // the command
    std::string user;        // who runs it
    std::string directory { "/run/vitre32-logon" };
    std::string test {};     // see Worker.h
};

// Shows the login screen on a console and starts the session of whoever logs on in its
// place. For "Switch User", there is another login screen on a console of its own, which
// then belongs to the session that begins there.
class Manager {
public:
    explicit Manager(Options options)
        : m_options(std::move(options))
    {
    }
    int Run();

private:
    using Clock = std::chrono::steady_clock;
    struct Process {
        pid_t id { -1 };
        int socket { -1 };
        explicit operator bool() const { return id > 0; }
    };
    struct Place {
        int console { 0 };
        enum class Shows { Nothing, LoginScreen, Session } shows { Shows::Nothing };
        Process process;     // of what it shows
        uid_t user { uid_t(-1) }; // of the session
        int foreign { -1 };  // the lock of one that was there before this program
        int listener { -1 }; // where the login screen finds us
        int client { -1 };   // the login screen
        Process attempt;     // to log on
        bool isReady { false };
        std::string automatic {}; // who may log on without a password, once
        Message start;       // what follows the login screen once that has ended
        int failures { 0 };
        Clock::time_point since {};
        Clock::time_point deadline {}; // for the login screen to end, or to begin again
    };
    using Places = std::list<Place>;

    Process StartWorker();
    std::string AutomaticUser() const;
    bool FindForeign();
    bool ShowLoginScreen(Place&);
    void ShowAnotherOne();
    void EndAttempt(Place&);
    void EndLoginScreen(Place&);
    bool HandleClient(Place&);
    void HandleAttempt(Place&, Message const&);
    void HandleSwitch();
    void Reap();
    void AttemptEnded(Place&);
    bool PlaceEnded(Places::iterator);
    bool CheckTimes(); // false if there is no point in going on
    void Forget(Places::iterator);
    int NextTimeout() const;
    bool IsConsoleUsed(int) const;
    void Stop();

    Options m_options;
    uid_t m_loginUser { 0 };
    gid_t m_loginGroup { 0 };
    Places m_places;
    int m_signals { -1 };
    int m_switch { -1 };
    bool m_hasFailed { false };
    bool m_hadBootScreen { false };
    std::string m_automatic; // for the first login screen
};

}

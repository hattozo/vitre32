// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Crawler.h"
#include "Protocol.h"

#include <chrono>
#include <condition_variable>
#include <list>
#include <mutex>

namespace Vitre::Index {

// The service: answers programs, and keeps the index fresh meanwhile.
class Server {
public:
    struct Options {
        std::string socket;
        std::filesystem::path stored; // empty to keep nothing
        std::vector<std::string> roots; // for tests; empty for all of the computer
        bool stays { false }; // or ends some minutes after the last program has gone
        std::chrono::milliseconds sleepsAfter { std::chrono::minutes(3) }; // without anyone who asks
    };
    explicit Server(Options);
    ~Server();

    // Until Stop(). False if there is another one already, or no place for the socket.
    bool Run();
    void Stop(); // from any thread or a signal

    // How long to wait between two looks at all directories, if the last one took that long.
    using Clock = std::chrono::steady_clock;
    enum class Reason { Search, Program, None }; // someone typed, a program is connected, or neither
    static Clock::duration PauseAfter(Clock::duration look, Reason);

private:
    struct Client {
        int socket { -1 };
        std::thread thread;
        std::mutex writing;
        std::atomic<bool> hasEnded { false };
    };
    void Serve(Client&);
    bool Send(Client&, Writer&);
    void SendStatus(Client&);
    void Tell(bool isChanged);
    void KeepFresh();
    void Tidy(bool isAtEnd);
    bool Sleep(bool isChanged); // false if it can't, as nothing is kept
    void Awake(); // waits until it is

    Options m_options;
    FileTree m_tree;
    Crawler m_crawler;
    std::vector<Id> m_userRoots;     // with the mutex of the tree
    std::uint64_t m_epoch { 0 };     // the same; numbers of entries are other ones after each
    std::atomic<bool> m_isStopping { false };
    std::atomic<bool> m_isForgotten { false }; // the index, by the wish of the user
    std::atomic<bool> m_isReady { false };
    std::atomic<bool> m_isAsleep { false }; // the names are only in the file, until someone asks
    int m_wake[2] { -1, -1 };

    std::mutex m_mutex; // for what follows
    std::list<Client> m_clients;
    std::condition_variable m_isWanted;
    std::condition_variable m_hasWoken;
    bool m_wantsRefresh { true };
    Clock::time_point m_lastRefresh;
    Clock::duration m_lookTook {};
};

}

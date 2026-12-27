// SPDX-License-Identifier: BSD-2-Clause
// Knows the names of all files, so that searching takes no time. The start menu and
// Explorer ask it since Windows Vista, and Search Everything in all versions.
#include <LibVitreIndex/Server.h>

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/wait.h>

int main(int argc, char** argv)
{
    using namespace Vitre::Index;
    Server::Options options;
    options.socket = SocketPath();
    options.stored = StoredPath();
    if (auto const* roots = std::getenv("VITRE_TEST_INDEX")) {
        // Folders, separated by colons
        std::string_view rest = roots;
        while (!rest.empty()) {
            auto const end = std::min(rest.find(':'), rest.size());
            if (end > 0)
                options.roots.emplace_back(rest.substr(0, end));
            rest.remove_prefix(std::min(end + 1, rest.size()));
        }
    }
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--stay") == 0) {
            options.stays = true;
        } else {
            std::cerr << "Usage: FileIndexer [--stay]\n";
            return 2;
        }
    }
    // Everything else on the computer is more important.
    ::setpriority(PRIO_PROCESS, 0, 5);
    // One thread waits for the signals, and tells the others.
    sigset_t signals;
    sigemptyset(&signals);
    for (int const signal : { SIGTERM, SIGINT, SIGHUP })
        sigaddset(&signals, signal);
    ::pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    Server server(options);
    std::thread([&] {
        int signal = 0;
        ::sigwait(&signals, &signal);
        server.Stop();
    }).detach();
    return server.Run() ? 0 : 1;
}

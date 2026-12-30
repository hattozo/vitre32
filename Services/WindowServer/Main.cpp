// SPDX-License-Identifier: BSD-2-Clause
#include "Server.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreFont/FontSettings.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <unistd.h>

static void PrintUsage(std::ostream& out)
{
    out << "Usage: WindowServer [options] [-- command [arguments...]]\n"
           "\n"
           "Runs the Vitre32 compositor: on a console, or in a window under X11 or\n"
           "another Wayland compositor. If a command is given, the compositor ends when\n"
           "it does, with the same exit status.\n"
           "\n"
           "  --socket NAME           the Wayland socket to create\n"
           "  --allow-virtual-input   let clients send fake input, for tests and remote\n"
           "                          control\n"
           "  --no-xwayland           only for Wayland programs, which starts faster\n"
           "  --start-early           start the command before X11 programs can run, which\n"
           "                          closes the descriptor $VITRE_XWAYLAND_READY then.\n"
           "                          $VITRE_DESKTOP_SHOWN gets a letter once the desktop\n"
           "                          is about to be seen\n"
           "  --debug                 log more\n"
           "  --help                  show this text\n";
}

int main(int argc, char** argv)
{
    Vitre::Options options;
    auto importance = WLR_ERROR;
    for (int i = 1; i < argc; ++i) {
        std::string_view const argument = argv[i];
        if (argument == "--") {
            options.command.assign(argv + i + 1, argv + argc);
            break;
        }
        if (argument == "--help") {
            PrintUsage(std::cout);
            return 0;
        }
        if (argument == "--allow-virtual-input") {
            options.allowVirtualInput = true;
        } else if (argument == "--no-xwayland") {
            options.hasXwayland = false;
        } else if (argument == "--start-early") {
            options.startsEarly = true;
        } else if (argument == "--debug") {
            importance = WLR_DEBUG;
        } else if (argument == "--socket" && i + 1 < argc) {
            options.socket = argv[++i];
        } else {
            std::cerr << "WindowServer: invalid argument '" << argument << "'\n\n";
            PrintUsage(std::cerr);
            return 2;
        }
    }

    wlr_log_init(importance, nullptr);
    // A client that disappears must not take the compositor along.
    std::signal(SIGPIPE, SIG_IGN);
    Vitre::XdgPaths::SetCursorEnvironment();
    Vitre::UseOwnFontConfiguration(); // before anything uses a font
    int status = 1;
    {
        Vitre::Server server(std::move(options));
        if (server.Start())
            status = server.Run();
    }
    // Everything is put away. What the driver of NVIDIA does after main() can crash,
    // and the next screen would have to wait until that is written down.
    std::cout.flush();
    std::cerr.flush();
    std::fflush(nullptr);
    ::_exit(status);
}

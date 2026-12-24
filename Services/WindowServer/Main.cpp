// SPDX-License-Identifier: BSD-2-Clause
#include "Server.h"

#include <LibVitreCore/XdgPaths.h>

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>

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
           "  --debug                 log more\n"
           "  --help                  show this text\n";
}

// Cursors are drawn by the compositor, Xwayland and many programs, which all
// find them this way.
static void UseVitre32Cursors()
{
    namespace XdgPaths = Vitre::XdgPaths;
    auto const theme = XdgPaths::IconTheme();
    std::string path;
    for (auto const& directory : XdgPaths::ResourceDirs())
        path += (path.empty() ? "" : ":") + (directory / "Icons").string();
    // Setting the path replaces the usual one.
    if (auto const* existing = std::getenv("XCURSOR_PATH"); existing && *existing) {
        path += std::string(":") + existing;
    } else {
        path += ":" + (XdgPaths::DataHome() / "icons").string() + ":" + (XdgPaths::Home() / ".icons").string();
        for (auto const& directory : XdgPaths::DataDirs())
            path += ":" + (directory / "icons").string();
    }
    ::setenv("XCURSOR_PATH", path.c_str(), 1);
    ::setenv("XCURSOR_THEME", theme.c_str(), 1);
    ::setenv("XCURSOR_SIZE", "24", 1);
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
    UseVitre32Cursors();
    Vitre::Server server(std::move(options));
    if (!server.Start())
        return 1;
    return server.Run();
}

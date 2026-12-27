// SPDX-License-Identifier: BSD-2-Clause
#include "MonitorWindow.h"
#include "Priority.h"

#include <LibVitreWayland/OnlyOne.h>

#include <LibVitreShell/Restrictions.h>

#include <QApplication>
#include <QCommandLineParser>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <ctime>
#include <cstdlib>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile std::sig_atomic_t s_child = 0;

// Starts Task Manager again if it crashed, unless it does so all the time. People
// need it most when things go wrong. Returns in the process that shows it.
static void Guard()
{
    std::array<std::time_t, 3> crashes {};
    for (;;) {
        pid_t const child = ::fork();
        if (child == 0) {
            // It has to be back at once, and writing a report can take long. One
            // byte means none, also where a program gets them.
            rlimit const limit { 1, 1 };
            ::setrlimit(RLIMIT_CORE, &limit);
        }
        if (child <= 0)
            return; // without a guard if that failed
        s_child = child;
        struct sigaction pass {};
        pass.sa_handler = [](int signal) { ::kill(pid_t(s_child), signal); };
        for (int const signal : { SIGTERM, SIGINT, SIGHUP })
            ::sigaction(signal, &pass, nullptr);
        int status = 0;
        while (::waitpid(child, &status, 0) < 0 && errno == EINTR) { }
        int const signal = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
        bool const crashed = signal == SIGSEGV || signal == SIGABRT || signal == SIGBUS || signal == SIGILL || signal == SIGFPE;
        auto const now = std::time(nullptr);
        if (!crashed || now - crashes[0] < 60)
            std::_Exit(signal ? 128 + signal : WEXITSTATUS(status));
        std::rotate(crashes.begin(), crashes.begin() + 1, crashes.end());
        crashes.back() = now;
        for (int const each : { SIGTERM, SIGINT, SIGHUP })
            ::signal(each, SIG_DFL);
    }
}

int main(int argc, char** argv)
{
    Guard();
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Task Manager"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.SystemMonitor"));
    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption const tab({ QStringLiteral("t"), QStringLiteral("open-tab") }, QStringLiteral("Tab: applications, processes, graphs, graphics, fs or network"), QStringLiteral("tab"));
    parser.addOption(tab);
    parser.process(app);
    if (Vitre::Restrictions::Refuses("NoTaskManager"))
        return 1;
    Vitre::OnlyOne onlyOne(QStringLiteral("SystemMonitor"), Vitre::OnlyOne::IfHanging::Replace);
    if (!onlyOne.Start(parser.value(tab)))
        return 0;
    Vitre::Priority::RaiseMyself();
    Vitre::MonitorWindow window;
    window.OpenTab(parser.value(tab));
    QObject::connect(&onlyOne, &Vitre::OnlyOne::Wanted, &window, [&window](QString const& page) {
        window.OpenTab(page);
        window.ComeBack();
    });
    window.show();
    int const result = app.exec();
    // Something in the background may hang, and closing must not wait for that.
    std::_Exit(result);
}

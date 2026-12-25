// SPDX-License-Identifier: BSD-2-Clause
// Locks the screen when asked to, when the user is away and before the computer
// sleeps. It always runs, so that nothing has to start when that happens.
//
//   LockScreen [--check PROGRAM]     another program in place of CheckPassword
//
// Settings.ini:
//   [ScreenLock]
//   Minutes=10          without input until it locks; 0 for never
//   BeforeSleep=true
#include "LockWidget.h"
#include "SleepWatcher.h"
#include "WelcomeWidget.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/SessionLocker.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QMessageBox>
#include <QPointer>

#include <algorithm>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("LockScreen"));
    app.setQuitOnLastWindowClosed(false);

    auto const arguments = app.arguments();
    Authenticator authenticator(arguments.size() == 3 && arguments[1] == QLatin1String("--check")
            ? arguments[2]
            : QCoreApplication::applicationDirPath() + QStringLiteral("/CheckPassword"));
    SessionLocker locker([&authenticator](QScreen*) -> QWidget* {
        if (Welcome::IsWanted())
            return new WelcomeWidget(authenticator);
        return new LockWidget(authenticator);
    });
    if (!locker.IsSupported()) {
        Log(LogLevel::Error, "LockScreen", "this compositor cannot lock the screen");
        return 1;
    }

    // In a window on another desktop, that one locks the screen.
    bool const nested = qEnvironmentVariableIsSet("VITRE_NESTED");
    SleepWatcher* sleep = nullptr;

    auto const lock = [&](bool asked) {
        if (locker.IsActive())
            return;
        // Better unlocked than locked for good.
        if (!authenticator.IsUsable()) {
            Log(LogLevel::Error, "LockScreen", "not locking the screen, as no password could unlock it");
            if (sleep)
                sleep->Ready();
            static QPointer<QMessageBox> open;
            if (asked && !open) {
                open = new QMessageBox(QMessageBox::Warning, QObject::tr("Lock"),
                    QObject::tr("The screen cannot be locked, because there is no way to check your password."));
                open->setAttribute(Qt::WA_DeleteOnClose);
                open->show();
            }
            return;
        }
        locker.Lock();
    };
    QObject::connect(&authenticator, &Authenticator::Checked, &locker, [&](Authenticator::Answer answer) {
        if (answer == Authenticator::Answer::Right)
            locker.Unlock(); }, Qt::QueuedConnection);
    QObject::connect(&locker, &SessionLocker::Refused, &app, [] { Log(LogLevel::Warning, "LockScreen", "another program already locked the screen"); });

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (int const minutes = std::clamp(settings.GetInt("ScreenLock", "Minutes").value_or(10), 0, 24 * 60); minutes > 0 && !nested) {
        auto* idle = new IdleWatcher(minutes * 60, &app);
        QObject::connect(idle, &IdleWatcher::Idle, &app, [&] { lock(false); });
    }
    if (settings.GetBool("ScreenLock", "BeforeSleep").value_or(true) && !nested) {
        sleep = new SleepWatcher(&app);
        QObject::connect(sleep, &SleepWatcher::LockNeeded, &app, [&] {
            if (locker.IsActive())
                sleep->Ready();
            else
                lock(false);
        });
        QObject::connect(&locker, &SessionLocker::Locked, sleep, &SleepWatcher::Ready);
    }

    // Last: it may ask to take over a lock whose program crashed.
    ShellClient shell;
    QObject::connect(&shell, &ShellClient::LockRequested, &app, [&] { lock(true); }, Qt::QueuedConnection);
    return app.exec();
}

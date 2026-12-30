// SPDX-License-Identifier: BSD-2-Clause
// The login screen, which runs as the session of a WindowServer. LogonManager
// tells it in $VITRE_LOGON_SOCKET where to find it.
#include "LoginWindow.h"
#include "OrbWindow.h"
#include "VistaWindow.h"
#include "WelcomeWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreShell/LogonView.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/StartSound.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QDir>
#include <QStandardPaths>

#include <functional>
#include <memory>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Login"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Login"));
    app.setQuitOnLastWindowClosed(false);

    LogonClient client(qEnvironmentVariable("VITRE_LOGON_SOCKET"));
    auto const directory = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/Vitre32");
    QDir().mkpath(directory);
    QStringList import;
    if (auto const program = qEnvironmentVariable("VITRE_LOGIN"); !program.isEmpty())
        import = { program, QStringLiteral("--import") };
    auto const state = directory + QStringLiteral("/Login.ini");
    auto const sessions = LoadSessions();
    auto const users = UserNames();
    // Only one of them exists at a time, as both listen to LogonManager.
    std::unique_ptr<QWidget> window;
    std::function<void(bool)> open = [&](bool welcome) {
        window.reset();
        if (welcome) {
            auto* screen = new WelcomeWindow(client, sessions, users, state);
            window.reset(screen);
            QObject::connect(screen, &WelcomeWindow::LoggedOn, &app, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection); // quit() would ask the window, which refuses
            QObject::connect(screen, &WelcomeWindow::ClassicWanted, &app, [&open] { open(false); }, Qt::QueuedConnection);
            screen->showFullScreen();
            return;
        }
        auto* dialog = new LoginWindow(client, sessions, users, state, import);
        window.reset(dialog);
        if (Welcome::IsAvailable() && !users.isEmpty())
            dialog->OfferWelcome();
        QObject::connect(dialog, &LoginWindow::WelcomeWanted, &app, [&open] { open(true); }, Qt::QueuedConnection);
        QObject::connect(dialog, &QDialog::accepted, &app, &QApplication::quit, Qt::QueuedConnection);
        dialog->show();
    };
    if (!LogonView::IsAvailable()) {
        open(Welcome::IsWanted() && !users.isEmpty());
        return app.exec();
    }
    // Windows Vista has no other window for this.
    auto const show = [&]() -> VistaWindow& {
        auto* screen = new VistaWindow(client, sessions, users, state, import);
        QObject::connect(screen, &VistaWindow::LoggedOn, &app, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection);
        screen->showFullScreen();
        window.reset(screen);
        return *screen;
    };
    bool const isAutomatic = !client.Automatic().isEmpty();
    bool const isFirst = OrbWindow::IsFirst(state);
    auto const playStart = [&] {
        auto const last = ConfigFile::Load(state.toStdString()).value_or(ConfigFile {});
        StartSound::Play(QString::fromStdString(last.Get("Last", "User").value_or("")), &app);
    };
    if (!isFirst || !OrbWindow::IsWanted()) {
        // After the computer has started, it is there at once, as in the original. After a
        // session it fades in, by the user's wish.
        if (isFirst)
            BeginWithoutCurtain();
        auto& screen = show();
        // By the user's wish, Windows 7 is heard even so, but with an automatic logon only as
        // the desktop appears, in place of the sound of the logon.
        if (isFirst && XdgPaths::IsSince("7") && isAutomatic) {
            QObject::connect(&screen, &VistaWindow::StartSoundWanted, &app, playStart);
            screen.LeaveStartSound();
        } else if (isFirst && XdgPaths::IsSince("7")) {
            playStart();
        }
        return app.exec();
    }
    auto* orb = new OrbWindow;
    window.reset(orb);
    QObject::connect(orb, &OrbWindow::Done, &app, [&] {
        CloseCurtain(&app, [&] {
            show();
            OpenCurtain();
        });
    }, Qt::QueuedConnection);
    orb->showFullScreen();
    playStart();
    return app.exec();
}

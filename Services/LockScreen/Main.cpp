// SPDX-License-Identifier: BSD-2-Clause
// Locks the screen when asked to, when the user is away and before the computer
// sleeps. It always runs, so that nothing has to start when that happens.
//
//   LockScreen [--check PROGRAM]     another program in place of CheckPassword
//   LockScreen --show-saver NAME     only shows a screen saver, until the user does something
//
// Settings.ini:
//   [ScreenLock]
//   Minutes=10          without input until it locks; 0 for never
//   BeforeSleep=true
//   [ScreenSaver]
//   Name=Pipes          which one; none without it
//   Minutes=10          without input until it is shown
#include "LockService.h"
#include "LockWidget.h"
#include "SleepWatcher.h"
#include "VistaWidget.h"
#include "WelcomeWidget.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreSavers/SaverWidget.h>
#include <LibVitreShell/LogonView.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/MainScreen.h>
#include <LibVitreWayland/SessionLocker.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

// On all screens, as a program of its own: whatever goes wrong in one must not take the
// lock along.
static int ShowSaver(QApplication& app, QString const& name)
{
    using namespace Vitre;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (!Saver::Make(name, settings))
        return 1;
    QList<SaverWidget*> shown;
    for (auto* screen : app.screens()) {
        auto* widget = new SaverWidget(name, settings, SaverWidget::Use::Screen);
        LayerOptions options;
        options.layer = LayerOptions::Layer::Overlay;
        options.keyboard = LayerOptions::Keyboard::Exclusive;
        options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        options.exclusiveZone = -1;
        options.screen = screen;
        options.name = QStringLiteral("screensaver");
        options.closed = [&app] { app.quit(); };
        if (!MakeLayerSurface(*widget, options))
            return 1;
        QObject::connect(widget, &SaverWidget::Ended, &app, &QCoreApplication::quit);
        widget->resize(screen->size());
        widget->show();
        shown << widget;
    }
    int const result = app.exec();
    qDeleteAll(shown);
    return result;
}

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("LockScreen"));
    app.setQuitOnLastWindowClosed(false);

    auto const arguments = app.arguments();
    if (arguments.size() == 3 && arguments[1] == QLatin1String("--show-saver"))
        return ShowSaver(app, arguments[2]);
    Authenticator authenticator(arguments.size() == 3 && arguments[1] == QLatin1String("--check")
            ? arguments[2]
            : QCoreApplication::applicationDirPath() + QStringLiteral("/CheckPassword"));
    LockService service;
    // Over what a locked screen shows, until the user is back
    QString saver;
    bool beginsWithSaver = false;
    QList<QPointer<SaverWidget>> savers;
    auto const cover = [&](QWidget* widget) {
        if (!beginsWithSaver || !widget)
            return widget;
        auto* shown = new SaverWidget(saver, ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}), SaverWidget::Use::Screen, widget);
        savers << shown;
        QObject::connect(shown, &SaverWidget::Ended, &app, [&] {
            beginsWithSaver = false;
            for (auto const& each : std::exchange(savers, {})) {
                if (each)
                    each->deleteLater();
            }
        }, Qt::QueuedConnection);
        QTimer::singleShot(0, shown, &SaverWidget::Cover);
        return widget;
    };
    bool logsOff = false;
    std::unique_ptr<ShellClient> shell;
    auto const create = [&](QScreen* screen) -> QWidget* {
        if (LogonView::IsAvailable()) {
            // The others stay black, as on the login screen.
            if (auto* main = MainScreen::Instance().Get(); main && screen != main)
                return nullptr;
            auto* widget = new VistaWidget(authenticator);
            QObject::connect(widget, &VistaWidget::SwitchWanted, &service, &LockService::SwitchWanted);
            return widget;
        }
        if (Welcome::IsWanted()) {
            auto* widget = new WelcomeWidget(authenticator);
            QObject::connect(widget, &WelcomeWidget::SwitchWanted, &service, &LockService::SwitchWanted);
            return widget;
        }
        auto* widget = new LockWidget(authenticator);
        QObject::connect(widget, &LockWidget::SwitchWanted, &service, &LockService::SwitchWanted);
        QObject::connect(widget, &LockWidget::LogOffWanted, &app, [&] { logsOff = true; });
        QObject::connect(widget, &LockWidget::EndWanted, &app, [&] { shell->LogOut(); });
        return widget;
    };
    SessionLocker locker([&](QScreen* screen) { return cover(create(screen)); });
    if (!locker.IsSupported()) {
        Log(LogLevel::Error, "LockScreen", "this compositor cannot lock the screen");
        return 1;
    }

    // In a window on another desktop, that one locks the screen.
    bool const nested = qEnvironmentVariableIsSet("VITRE_NESTED");
    SleepWatcher* sleep = nullptr;
    std::chrono::steady_clock::time_point untilSilent {};

    // Returns whether it is locked, or will be in a moment.
    auto const lock = [&](bool asked) {
        if (locker.IsActive())
            return true;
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
            return false;
        }
        // At once by the user's wish. Only the way back turns dark in between.
        locker.Lock();
        // As recorded in Windows XP, where the Welcome screen means leaving the session
        if (asked && Welcome::IsWanted() && !XdgPaths::IsSince("Vista"))
            untilSilent = std::chrono::steady_clock::now() + std::min<std::chrono::milliseconds>(Sound::PlayAtEnd("WindowsLogoff"), std::chrono::seconds(2));
        return true;
    };
    QObject::connect(&authenticator, &Authenticator::Checked, &locker, [&](Authenticator::Answer answer) {
        if (answer == Authenticator::Answer::Right)
            CloseCurtain(&locker, [&] {
                locker.Unlock();
                if (std::exchange(logsOff, false)) {
                    // The taskbar closes all programs first, which may ask about saving.
                    QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Session"), QStringLiteral("org.vitre32.Session"), QStringLiteral("LogOff")), QDBus::NoBlock);
                    return;
                }
                if (XdgPaths::IsSince("Vista") || Welcome::IsWanted())
                    Sound::Play("WindowsLogon");
            }); }, Qt::QueuedConnection);
    QObject::connect(&locker, &SessionLocker::Refused, &app, [] { Log(LogLevel::Warning, "LockScreen", "another program already locked the screen"); });

    // Nobody else may get at this session, so the lock comes first.
    bool isLocked = false;
    bool isSwitching = false;
    auto const leave = [&] {
        if (!std::exchange(isSwitching, false))
            return;
        // A session that is not in front has no sound any more.
        auto const wait = std::chrono::duration_cast<std::chrono::milliseconds>(untilSilent - std::chrono::steady_clock::now());
        QTimer::singleShot(std::max(wait, std::chrono::milliseconds(0)), &app, [] {
            if (SwitchUser::ShowLoginScreen())
                return;
            Log(LogLevel::Error, "LockScreen", "the login screen could not be started");
            OpenCurtain();
        });
    };
    QObject::connect(&locker, &SessionLocker::Locked, &app, [&] {
        isLocked = true;
        leave();
    });
    QObject::connect(&authenticator, &Authenticator::Checked, &app, [&](Authenticator::Answer answer) {
        if (answer == Authenticator::Answer::Right)
            isLocked = false; });
    QObject::connect(&service, &LockService::SwitchWanted, &app, [&] {
        // Since Windows Vista, it turns dark first. The compositor stays so until this
        // user is back and everything is on the screen again.
        CloseCurtain(&app, [&] {
            isSwitching = true;
            if (isLocked)
                leave();
            else if (!lock(true)) {
                isSwitching = false;
                OpenCurtain();
            }
        });
    });

    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    // With a screen saver, the lock is only asked for on the way back, but it is there from
    // the start.
    std::unique_ptr<IdleWatcher> idle;
    int waits = -1;
    auto const watch = [&] {
        auto const now = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        auto const name = QString::fromStdString(now.Get("ScreenSaver", "Name").value_or(""));
        saver = !name.isEmpty() && Saver::Make(name, now) ? name : QString();
        int const untilLocked = std::clamp(now.GetInt("ScreenLock", "Minutes").value_or(10), 0, 24 * 60);
        int const minutes = saver.isEmpty() ? untilLocked : std::clamp(now.GetInt("ScreenSaver", "Minutes").value_or(untilLocked > 0 ? untilLocked : 10), 1, 24 * 60);
        if (minutes == waits || nested)
            return;
        waits = minutes;
        idle.reset(minutes > 0 ? new IdleWatcher(minutes * 60) : nullptr);
        if (!idle)
            return;
        QObject::connect(idle.get(), &IdleWatcher::Idle, &app, [&] {
            if (locker.IsActive())
                return;
            bool const locks = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetInt("ScreenLock", "Minutes").value_or(10) > 0;
            beginsWithSaver = !saver.isEmpty();
            if (locks && lock(false))
                return;
            beginsWithSaver = false;
            if (!saver.isEmpty())
                QProcess::startDetached(QCoreApplication::applicationFilePath(), { QStringLiteral("--show-saver"), saver });
        });
    };
    watch();
    QObject::connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, &app, watch);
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
    shell = std::make_unique<ShellClient>();
    QObject::connect(shell.get(), &ShellClient::LockRequested, &app, [&] { lock(true); }, Qt::QueuedConnection);
    return app.exec();
}

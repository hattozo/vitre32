// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/Power.h>

#include <optional>

class QDialog;

namespace Vitre {

class ClosingView;
class ShellClient;

// Logs off, shuts down or restarts as Windows does it: first all programs are
// closed, also those in the tray, then comes the Welcome screen of Windows XP, or nothing but the
// wallpaper, then the sound, in Windows Vista the screen turns dark, and only then
// does it happen.
class SessionEnd final : public QObject {
    Q_OBJECT
public:
    // Nothing for logging off
    static void Start(ShellClient&, std::optional<Power::Action>);

private:
    SessionEnd(ShellClient&, std::optional<Power::Action>);
    void CloseWindows();
    void Look();
    void Ask(QStringList const& names);
    // Since Windows Vista: the programs that are still there, on the dimmed desktop
    void ShowPrograms();
    void CloseBackground(); // those that only have an icon in the tray
    void EndByForce();
    void Cancel();
    void Finish();
    void Say(bool isScreenShown); // with the sound, and then the end
    // With the policy "Verbose vs normal status messages", which names each step
    void FinishVerbosely();
    void TellStatus(QString const&);
    void TurnDark(); // since Windows Vista, before that
    void Leave();
    void GoBack(); // the system refused

    ShellClient& m_shell;
    std::optional<Power::Action> const m_action;
    QTimer m_timer;
    int m_looks { 0 };
    QPointer<QDialog> m_question;
    QPointer<ClosingView> m_view;
    Launcher m_launcher; // for icons
    struct Background {
        qint64 process { 0 };
        QString name;
        QIcon icon;
    };
    QList<Background> m_background;
    bool m_isInBackground { false }; // no window is left, and those are ending
    bool m_isForced { false };
    bool m_isLeaving { false };
};

// So that other programs of ours can ask for it, such as Task Manager. Anybody on this bus
// could do all of that with less care anyway.
class SessionService final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.vitre32.Session")
public:
    explicit SessionService(ShellClient& shell);

public Q_SLOTS:
    void LogOff();
    void ShutDown(bool restart);

private:
    ShellClient& m_shell;
};

}

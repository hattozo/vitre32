// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "LogonClient.h"
#include "Sessions.h"

#include <LibVitreShell/LogonView.h>

namespace Vitre {

// The logon screen of Windows Vista: the pictures of all users, of which the
// chosen one grows and asks for the password.
class VistaWindow final : public LogonView {
    Q_OBJECT
public:
    // As for LoginWindow
    VistaWindow(LogonClient&, QList<Session>, QStringList const& users, QString state, QStringList importCommand);

    // The computer has just started and logs on by itself: the sound of the start is left to
    // the session, unless that comes to nothing.
    void LeaveStartSound() { m_owesSound = true; }

Q_SIGNALS:
    void LoggedOn();
    void StartSoundWanted(); // nobody else will play it

protected:
    void closeEvent(QCloseEvent*) override;

private Q_SLOTS:
    void UpdateRunning();

private:
    struct Person {
        QString id;
        User shown;
        QString session {}; // that is already there, see SwitchUser
    };
    void ShowEverybody();
    void Ask();
    void Choose(int index);
    void LogOnAutomatically();
    void Submit();
    void LogIn(QStringList const& command, QStringList const& environment);
    void Refuse(QString const& why, bool isError);
    void FillOptions();

    void PayStartSound()
    {
        if (std::exchange(m_owesSound, false))
            Q_EMIT StartSoundWanted();
    }

    bool m_owesSound { false };
    LogonClient& m_client;
    QList<Session> const m_sessions;
    QString const m_state;
    QStringList const m_importCommand;
    QList<Person> m_people;
    int m_chosen { -1 }; // none for a name that is typed
    int m_session { 0 };
    QString m_typed;
    QString m_told;
    bool m_isImporting { false };
};

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/LogonMessage.h>

#include <QObject>
#include <QSocketNotifier>
#include <QStringList>

#include <memory>

namespace Vitre {

// Speaks with LogonManager (LogonMessage.h): it asks questions, usually one for the
// password, and then starts a session.
class LogonClient final : public QObject {
    Q_OBJECT
public:
    explicit LogonClient(QString const& socket, QObject* parent = nullptr);
    ~LogonClient() override;

    bool IsUsable() const { return m_socket >= 0; }
    bool IsBusy() const { return m_state != State::Idle; }

    // Logs this user in, and starts the command once everything is right.
    void LogIn(QString const& user, QString const& password, QStringList const& command, QStringList const& environment);
    void Answer(QString const&); // to Asked()
    void Cancel();

Q_SIGNALS:
    // Something other than the password, such as a code
    void Asked(QString const& question, bool isSecret);
    void Told(QString const& text); // something to show
    void Refused();                 // the name or the password is wrong
    void Failed(QString const& why);
    void Started(); // the login screen has to end now

private:
    enum class State { Idle, Checking, Starting, Cancelling };

    void Send(QStringList const&);
    void Read();
    void Received(Logon::Message const&);
    void Forget();
    void HangUp();

    int m_socket { -1 };
    std::unique_ptr<QSocketNotifier> m_notifier;
    State m_state { State::Idle };
    QString m_password;
    QStringList m_command;
    QStringList m_environment;
};

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QJsonObject>
#include <QLocalSocket>
#include <QStringList>

namespace Vitre {

// Speaks with greetd, see greetd-ipc(7): it asks questions, usually one for the
// password, and then starts a session.
class GreetdClient final : public QObject {
    Q_OBJECT
public:
    explicit GreetdClient(QString const& socket, QObject* parent = nullptr);

    bool IsUsable() const { return m_socket.state() == QLocalSocket::ConnectedState; }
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
    enum class State { Idle, Creating, Answering, Starting, Cancelling };

    void Send(QJsonObject const&);
    void Read();
    void Received(QJsonObject const&);
    void Respond(QJsonValue const&);
    void Forget();

    QLocalSocket m_socket;
    QByteArray m_data;
    State m_state { State::Idle };
    QString m_password;
    QStringList m_command;
    QStringList m_environment;
};

}

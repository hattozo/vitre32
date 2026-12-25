// SPDX-License-Identifier: BSD-2-Clause
#include "GreetdClient.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <cstring>

namespace Vitre {

static constexpr quint32 s_longest = 1024 * 1024; // of a message

GreetdClient::GreetdClient(QString const& socket, QObject* parent)
    : QObject(parent)
{
    connect(&m_socket, &QLocalSocket::readyRead, this, &GreetdClient::Read);
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        // It also hangs up after it has started the session.
        if (std::exchange(m_state, State::Idle) != State::Idle)
            Q_EMIT Failed(tr("The login service has ended."));
    });
    if (socket.isEmpty())
        return;
    m_socket.connectToServer(socket);
    m_socket.waitForConnected(5000);
}

void GreetdClient::Send(QJsonObject const& message)
{
    auto const text = QJsonDocument(message).toJson(QJsonDocument::Compact);
    auto const size = quint32(text.size()); // in the order of this computer
    m_socket.write(reinterpret_cast<char const*>(&size), sizeof size);
    m_socket.write(text);
    m_socket.flush();
}

void GreetdClient::Read()
{
    m_data += m_socket.readAll();
    quint32 size = 0;
    while (m_data.size() >= qsizetype(sizeof size)) {
        std::memcpy(&size, m_data.constData(), sizeof size);
        if (size > s_longest) {
            m_socket.abort();
            return;
        }
        if (m_data.size() < qsizetype(sizeof size + size))
            return;
        auto const message = QJsonDocument::fromJson(m_data.mid(sizeof size, size)).object();
        m_data.remove(0, qsizetype(sizeof size + size));
        Received(message);
    }
}

void GreetdClient::LogIn(QString const& user, QString const& password, QStringList const& command, QStringList const& environment)
{
    if (IsBusy())
        return;
    if (!IsUsable()) {
        Q_EMIT Failed(tr("The login service greetd is not running."));
        return;
    }
    m_password = password;
    m_command = command;
    m_environment = environment;
    m_state = State::Creating;
    Send({ { QStringLiteral("type"), QStringLiteral("create_session") }, { QStringLiteral("username"), user } });
}

void GreetdClient::Respond(QJsonValue const& answer)
{
    QJsonObject message { { QStringLiteral("type"), QStringLiteral("post_auth_message_response") } };
    if (!answer.isNull())
        message.insert(QStringLiteral("response"), answer);
    Send(message);
}

void GreetdClient::Answer(QString const& text)
{
    if (m_state == State::Answering)
        Respond(text);
}

void GreetdClient::Forget()
{
    m_password.fill(QLatin1Char('x'));
    m_password.clear();
}

void GreetdClient::Cancel()
{
    Forget();
    if (m_state == State::Idle || m_state == State::Starting)
        return;
    m_state = State::Cancelling;
    Send({ { QStringLiteral("type"), QStringLiteral("cancel_session") } });
}

void GreetdClient::Received(QJsonObject const& message)
{
    auto const type = message.value(QStringLiteral("type")).toString();
    if (m_state == State::Cancelling) {
        // Whatever it says, nothing is left of the attempt.
        m_state = State::Idle;
        return;
    }
    if (type == QLatin1String("auth_message")) {
        m_state = State::Answering;
        auto const kind = message.value(QStringLiteral("auth_message_type")).toString();
        auto const text = message.value(QStringLiteral("auth_message")).toString();
        if (kind == QLatin1String("info") || kind == QLatin1String("error")) {
            Q_EMIT Told(text);
            Respond({});
        } else if (!m_password.isNull()) {
            // The first question is for the password.
            Respond(m_password);
            Forget();
        } else {
            Q_EMIT Asked(text, kind != QLatin1String("visible"));
        }
        return;
    }
    if (type == QLatin1String("success")) {
        if (m_state == State::Starting) {
            m_state = State::Idle;
            Q_EMIT Started();
            return;
        }
        Forget();
        m_state = State::Starting;
        Send({ { QStringLiteral("type"), QStringLiteral("start_session") }, { QStringLiteral("cmd"), QJsonArray::fromStringList(m_command) }, { QStringLiteral("env"), QJsonArray::fromStringList(m_environment) } });
        return;
    }
    // An error. greetd wants to hear that the attempt is over.
    bool const isRefused = message.value(QStringLiteral("error_type")).toString() == QLatin1String("auth_error");
    auto const why = message.value(QStringLiteral("description")).toString();
    m_state = State::Answering;
    Cancel();
    if (isRefused)
        Q_EMIT Refused();
    else
        Q_EMIT Failed(why);
}

}

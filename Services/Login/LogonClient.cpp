// SPDX-License-Identifier: BSD-2-Clause
#include "LogonClient.h"

#include <fcntl.h>
#include <unistd.h>

#include <utility>

namespace Vitre {

LogonClient::LogonClient(QString const& socket, QObject* parent)
    : QObject(parent)
{
    if (socket.isEmpty())
        return;
    m_socket = Logon::Connect(socket.toStdString());
    if (m_socket < 0)
        return;
    ::fcntl(m_socket, F_SETFL, O_NONBLOCK);
    m_notifier = std::make_unique<QSocketNotifier>(m_socket, QSocketNotifier::Read);
    connect(m_notifier.get(), &QSocketNotifier::activated, this, &LogonClient::Read);
}

LogonClient::~LogonClient()
{
    Forget();
    HangUp();
}

void LogonClient::HangUp()
{
    if (m_notifier) {
        m_notifier->setEnabled(false);
        m_notifier.release()->deleteLater(); // it may be the one that calls this
    }
    if (m_socket >= 0)
        ::close(std::exchange(m_socket, -1));
}

void LogonClient::Send(QStringList const& texts)
{
    Logon::Message message;
    for (auto const& text : texts)
        message.push_back(text.toStdString());
    bool const isSent = Logon::Send(m_socket, message);
    for (auto& text : message)
        Logon::Wipe(text);
    if (!isSent && std::exchange(m_state, State::Idle) != State::Idle)
        QMetaObject::invokeMethod(this, [this] { Q_EMIT Failed(tr("The login service does not answer.")); }, Qt::QueuedConnection);
}

void LogonClient::Read()
{
    bool isOpen = true;
    while (m_socket >= 0) {
        auto const message = Logon::Receive(m_socket, &isOpen);
        if (!message)
            break;
        Received(*message);
    }
    if (isOpen || m_socket < 0)
        return;
    HangUp();
    if (std::exchange(m_state, State::Idle) != State::Idle)
        Q_EMIT Failed(tr("The login service has ended."));
}

void LogonClient::LogIn(QString const& user, QString const& password, QStringList const& command, QStringList const& environment)
{
    if (IsBusy())
        return;
    if (!IsUsable()) {
        Q_EMIT Failed(tr("The login service of Vitre32 is not running."));
        return;
    }
    m_password = password;
    m_command = command;
    m_environment = environment;
    m_state = State::Checking;
    Send({ QStringLiteral("login"), user });
}

void LogonClient::LogInAutomatically(QStringList const& command, QStringList const& environment)
{
    m_automatic.clear();
    if (IsBusy())
        return;
    if (!IsUsable()) {
        Q_EMIT Failed(tr("The login service of Vitre32 is not running."));
        return;
    }
    m_command = command;
    m_environment = environment;
    m_state = State::Checking;
    Send({ QStringLiteral("automatic") });
}

void LogonClient::LookForPasswords(QStringList const& users)
{
    for (auto const& user : users) {
        if (IsUsable())
            Send({ QStringLiteral("blank"), user });
    }
}

void LogonClient::Answer(QString const& text)
{
    if (m_state == State::Checking)
        Send({ QStringLiteral("answer"), text });
}

void LogonClient::Forget()
{
    m_password.fill(QLatin1Char('x'));
    m_password.clear();
}

void LogonClient::Cancel()
{
    Forget();
    if (m_state != State::Checking)
        return;
    m_state = State::Cancelling;
    Send({ QStringLiteral("cancel") });
}

void LogonClient::Received(Logon::Message const& message)
{
    if (message.empty())
        return;
    auto const& what = message.front();
    auto const text = QString::fromStdString(message.back());
    if (what == "blank" && message.size() == 3) {
        if (auto const user = QString::fromStdString(message[1]); message[2] == "yes" && !m_blank.contains(user)) {
            m_blank << user;
            Q_EMIT FoundBlank(user);
        }
        return;
    }
    if (m_state == State::Cancelling) {
        // What comes before that belongs to the attempt that is over.
        if (what == "cancelled")
            m_state = State::Idle;
        return;
    }
    if (what == "started") {
        m_state = State::Idle;
        Q_EMIT Started();
    } else if (what == "refused" || what == "failed") {
        if (m_state == State::Idle)
            return;
        Forget();
        m_state = State::Idle;
        if (what == "refused")
            Q_EMIT Refused();
        else
            Q_EMIT Failed(text);
    } else if (m_state != State::Checking) {
        return;
    } else if (what == "tell") {
        Q_EMIT Told(text);
    } else if (what == "ask" && message.size() == 3) {
        // The first question is for the password.
        if (!m_password.isNull()) {
            Answer(m_password);
            Forget();
        } else {
            Q_EMIT Asked(text, message[1] != "visible");
        }
    } else if (what == "ready") {
        Forget();
        m_state = State::Starting;
        Send(QStringList { QStringLiteral("start"), QString::number(m_command.size()) } + m_command + m_environment);
    }
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "Helper.h"

#include <QFileInfo>
#include <QLocalSocket>
#include <QProcess>

namespace Vitre {

// Since polkit 127, systemd starts the helper for whoever connects.
static constexpr auto s_socket = "/run/polkit/agent-helper.socket";
static constexpr char const* s_programs[] = {
    "/usr/lib/polkit-1/polkit-agent-helper-1",
    "/usr/libexec/polkit-agent-helper-1",
    "/usr/lib/policykit-1/polkit-agent-helper-1",
    "/usr/local/lib/polkit-1/polkit-agent-helper-1", // FreeBSD
    "/usr/local/libexec/polkit-agent-helper-1",      // OpenBSD
    "/usr/pkg/libexec/polkit-agent-helper-1",        // NetBSD
};

static QString Program()
{
    if (auto const own = qEnvironmentVariable("VITRE_TEST_POLKIT_HELPER"); !own.isEmpty())
        return own;
    for (auto const* program : s_programs) {
        if (QFileInfo::exists(QLatin1String(program)))
            return QLatin1String(program);
    }
    return {};
}

bool Helper::IsInstalled() { return !Program().isEmpty(); }

Helper::Helper() = default;

Helper::~Helper()
{
    if (!m_device)
        return;
    m_device->disconnect(this);
    // It ends once nobody listens, and what it asked last counts as not answered.
    if (auto* process = qobject_cast<QProcess*>(m_device.get())) {
        process->closeWriteChannel();
        process->closeReadChannel(QProcess::StandardOutput);
        if (process->state() != QProcess::NotRunning) {
            connect(process, &QProcess::finished, process, &QObject::deleteLater);
            m_device.release();
        }
    }
}

void Helper::Start(QString const& login, QString const& cookie)
{
    auto const line = cookie.toUtf8() + '\n';
    if (qEnvironmentVariableIsEmpty("VITRE_TEST_POLKIT_HELPER") && QFileInfo::exists(QLatin1String(s_socket))) {
        auto socket = std::make_unique<QLocalSocket>();
        connect(socket.get(), &QLocalSocket::disconnected, this, [this] { End(false); });
        connect(socket.get(), &QLocalSocket::errorOccurred, this, [this] { End(false); });
        connect(socket.get(), &QLocalSocket::readyRead, this, &Helper::Read);
        m_device = std::move(socket);
        static_cast<QLocalSocket*>(m_device.get())->connectToServer(QLatin1String(s_socket));
        m_device->write(login.toUtf8() + '\n' + line);
        return;
    }
    auto process = std::make_unique<QProcess>();
    process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(process.get(), &QProcess::finished, this, [this] { End(false); });
    connect(process.get(), &QProcess::errorOccurred, this, [this] { End(false); });
    connect(process.get(), &QProcess::readyRead, this, &Helper::Read);
    m_device = std::move(process);
    static_cast<QProcess*>(m_device.get())->start(Program(), { login });
    // Not as an argument, which others could see
    m_device->write(line);
}

void Helper::Answer(QString const& text)
{
    if (!m_device || m_hasEnded)
        return;
    // Only one line, whatever was pasted
    auto line = text.toUtf8();
    line = line.left(line.indexOf('\n') < 0 ? line.size() : line.indexOf('\n')) + '\n';
    m_device->write(line);
    line.fill('x');
}

void Helper::Read()
{
    while (!m_hasEnded && m_device->canReadLine()) {
        auto line = m_device->readLine();
        line.chop(1);
        line = Unescaped(line);
        auto const rest = [&line](qsizetype length) { return QString::fromUtf8(line.mid(length)).trimmed(); };
        if (line.startsWith("PAM_PROMPT_ECHO_OFF "))
            Q_EMIT Asks(rest(20), true);
        else if (line.startsWith("PAM_PROMPT_ECHO_ON "))
            Q_EMIT Asks(rest(19), false);
        else if (line.startsWith("PAM_ERROR_MSG "))
            Q_EMIT Tells(rest(14));
        else if (line.startsWith("PAM_TEXT_INFO "))
            Q_EMIT Tells(rest(14));
        else
            End(line == "SUCCESS");
    }
}

void Helper::End(bool isAllowed)
{
    if (!m_hasEnded && m_device) {
        // It may have said how it ended right before it did.
        if (!isAllowed && m_device->canReadLine()) {
            Read();
            if (m_hasEnded)
                return;
        }
        m_hasEnded = true;
        Q_EMIT Finished(isAllowed);
    }
}

QByteArray Unescaped(QByteArray const& text)
{
    QByteArray result;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            result += text[i];
            continue;
        }
        char const next = text[++i];
        if (next >= '0' && next <= '7') {
            int value = 0;
            int count = 0;
            for (; count < 3 && i < text.size() && text[i] >= '0' && text[i] <= '7'; ++count, ++i)
                value = value * 8 + (text[i] - '0');
            --i;
            result += char(value);
            continue;
        }
        static constexpr char s_from[] = "bfnrtv";
        static constexpr char s_to[] = "\b\f\n\r\t\v";
        auto const* found = std::char_traits<char>::find(s_from, 6, next);
        result += found ? s_to[found - s_from] : next;
    }
    return result;
}

}

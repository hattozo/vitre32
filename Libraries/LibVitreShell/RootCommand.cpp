// SPDX-License-Identifier: BSD-2-Clause
#include "RootCommand.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>

#include <memory>
#include <unistd.h>

namespace Vitre {

// Tells a wrong password from a command that failed.
static constexpr char const* s_started = "VITRE-STARTED";

bool RootCommand::HasSudo() { return !QStandardPaths::findExecutable(QStringLiteral("sudo")).isEmpty(); }
bool RootCommand::NeedsPassword() { return ::geteuid() != 0 && HasSudo(); }

void RootCommand::Start(QStringList const& command, bool asRoot, QString const& password)
{
    if (m_process)
        return;
    m_output.clear();
    m_line.clear();
    m_hasStarted = false;
    m_log = std::make_unique<QTemporaryFile>(QDir::tempPath() + QStringLiteral("/vitre32-packages-XXXXXX.log"));
    if (!m_log->open()) {
        QMetaObject::invokeMethod(this, [this] {
            m_output = tr("There is no space for a temporary file.").toUtf8();
            Q_EMIT Finished(1);
        }, Qt::QueuedConnection);
        return;
    }
    QStringList all;
    bool const withSudo = asRoot && NeedsPassword();
    if (withSudo)
        all << QStringLiteral("sudo") << QStringLiteral("-S") << QStringLiteral("-k") << QStringLiteral("-p") << QString() << QStringLiteral("--");
    // Its output is read by a program.
    all << QStringLiteral("env") << QStringLiteral("LC_ALL=C") << QStringLiteral("sh") << QStringLiteral("-c") << QStringLiteral("echo %1; exec \"$@\"").arg(QLatin1String(s_started)) << QStringLiteral("sh");
    if (asRoot && QFileInfo(QStringLiteral("/run/systemd/system")).isDir() && !QStandardPaths::findExecutable(QStringLiteral("systemd-inhibit")).isEmpty())
        all << QStringLiteral("systemd-inhibit") << QStringLiteral("--what=shutdown:sleep") << QStringLiteral("--who=Vitre32") << QStringLiteral("--why=The system is being changed") << QStringLiteral("--mode=block");
    all += command;

    // It has no parent, as that would end it together with this program.
    m_process = new QProcess;
    m_process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    m_process->setStandardOutputFile(m_log->fileName(), QIODevice::Append);
    auto* process = m_process;
    connect(process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) { Ended(status == QProcess::NormalExit ? code : 1); });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        m_hasStarted = true;
        m_output = process->errorString().toUtf8();
        Ended(127);
    });
    process->start(all.takeFirst(), all);
    if (withSudo) {
        auto line = password.toUtf8() + '\n';
        process->write(line);
        line.fill('x');
    }
    process->closeWriteChannel();
    m_timer.disconnect();
    connect(&m_timer, &QTimer::timeout, this, &RootCommand::Read);
    m_timer.start(100);
}

void RootCommand::Read()
{
    // Another process moves the file's end, so this one has a position of its own.
    QFile file(m_log->fileName());
    static constexpr int most = 16 * 1024 * 1024;
    qint64 const begin = m_log->pos();
    if (!file.open(QIODevice::ReadOnly) || !file.seek(begin))
        return;
    auto text = file.read(most);
    m_log->seek(begin + text.size());
    for (char const c : text) {
        if (c != '\n') {
            m_line += c;
            continue;
        }
        // What was before a carriage return would be overwritten.
        if (m_line.endsWith('\r'))
            m_line.chop(1);
        m_line = m_line.mid(m_line.lastIndexOf('\r') + 1);
        auto const line = std::exchange(m_line, {});
        if (line == s_started) {
            m_hasStarted = true;
            m_output.clear(); // sudo's own words
            continue;
        }
        m_output += line + '\n';
        if (m_hasStarted)
            Q_EMIT Wrote(QString::fromUtf8(line));
    }
}

void RootCommand::Ended(int code)
{
    m_timer.stop();
    Read();
    if (!m_line.isEmpty())
        m_output += std::exchange(m_line, {}) + '\n';
    m_process->deleteLater();
    m_process = nullptr;
    m_log.reset();
    if (m_hasStarted)
        Q_EMIT Finished(code);
    else
        Q_EMIT WrongPassword();
}

}

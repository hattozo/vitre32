// SPDX-License-Identifier: BSD-2-Clause
#include "Authenticator.h"

namespace Vitre32 {

Authenticator::Authenticator(QString program, QObject* parent)
    : QObject(parent)
    , m_program(std::move(program))
{
    m_process.setProcessChannelMode(QProcess::ForwardedChannels);
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        bool const normal = status == QProcess::NormalExit;
        Q_EMIT Checked(normal && code == 0 ? Answer::Right : normal && code == 1 ? Answer::Wrong : Answer::Failed);
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            Q_EMIT Checked(Answer::Failed);
    });
    connect(&m_process, &QProcess::started, this, [this] { m_process.closeWriteChannel(); });
}

bool Authenticator::IsUsable() const
{
    QProcess test;
    test.setProcessChannelMode(QProcess::ForwardedChannels);
    test.start(m_program, { QStringLiteral("--test") });
    return test.waitForFinished(5000) && test.exitStatus() == QProcess::NormalExit && test.exitCode() == 0;
}

void Authenticator::Check(QString const& password)
{
    if (IsBusy())
        return;
    m_process.start(m_program, QStringList {});
    auto bytes = password.toUtf8() + '\n';
    m_process.write(bytes);
    bytes.fill(0);
}

}

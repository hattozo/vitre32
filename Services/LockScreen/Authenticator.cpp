// SPDX-License-Identifier: BSD-2-Clause
#include "Authenticator.h"

namespace Vitre {

Authenticator::Authenticator(QString program, QObject* parent)
    : QObject(parent)
    , m_program(std::move(program))
{
    m_process.setProcessChannelMode(QProcess::ForwardedChannels);
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        bool const normal = status == QProcess::NormalExit;
        auto const answer = normal && code == 0 ? Answer::Right : normal && code == 1 ? Answer::Wrong : Answer::Failed;
        if (m_isOther)
            Q_EMIT CheckedOther(answer);
        else
            Q_EMIT Checked(answer);
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            m_isOther ? Q_EMIT CheckedOther(Answer::Failed) : Q_EMIT Checked(Answer::Failed);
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
    m_isOther = false;
    Start(m_program, {}, password);
}

void Authenticator::CheckOther(QString const& login, QString const& password)
{
    if (IsBusy())
        return;
    m_isOther = true;
    // Another program stands in for CheckPassword in tests, and then for su as well.
    if (!m_program.endsWith(QLatin1String("/CheckPassword")))
        Start(m_program, { QStringLiteral("--user"), login }, password);
    else
        Start(QStringLiteral("su"), { QStringLiteral("-c"), QStringLiteral(":"), QStringLiteral("--"), login }, password);
}

void Authenticator::Start(QString const& program, QStringList const& arguments, QString const& password)
{
    m_process.start(program, arguments);
    auto bytes = password.toUtf8() + '\n';
    m_process.write(bytes);
    bytes.fill(0);
}

}

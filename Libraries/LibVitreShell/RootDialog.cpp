// SPDX-License-Identifier: BSD-2-Clause
#include "RootDialog.h"

#include "SecureScreen.h"

#include <QIcon>
#include <QMessageBox>
#include <QProcess>

#include <unistd.h>

namespace Vitre {

bool RootDialog::Run(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command)
{
    if (::geteuid() != 0 && !RootCommand::HasSudo()) {
        QMessageBox::warning(parent, title, tr("This needs the program sudo, which is not installed. An administrator can run this instead:\n\n%1").arg(command.join(QLatin1Char(' '))));
        return false;
    }
    RootDialog dialog(parent, title, purpose, command);
    return SecureScreen::Exec(dialog) == QDialog::Accepted;
}

std::unique_ptr<QProcess> RootDialog::Open(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command)
{
    if (::geteuid() != 0 && !RootCommand::HasSudo()) {
        QMessageBox::warning(parent, title, tr("This needs the program sudo, which is not installed."));
        return {};
    }
    RootDialog dialog(parent, title, purpose, command);
    dialog.m_goesOn = true;
    return SecureScreen::Exec(dialog) == QDialog::Accepted ? std::move(dialog.m_program) : nullptr;
}

static PasswordDialog::Request RequestFor(QWidget* parent, QString const& title, QString const& purpose)
{
    return {
        .title = title,
        .purpose = purpose.left(1).toUpper() + purpose.mid(1),
        .text = RootDialog::tr("To %1, type the password that you use to administer this computer. It is usually your own.").arg(purpose),
        .icon = parent ? parent->window()->windowIcon() : QIcon(),
        .administrators = {},
        .details = {},
        .needsPassword = RootCommand::NeedsPassword(),
    };
}

RootDialog::RootDialog(QWidget* parent, QString const& title, QString const& purpose, QStringList command)
    : PasswordDialog(parent, RequestFor(parent, title, purpose))
    , m_command(std::move(command))
{
    connect(this, &PasswordDialog::Answered, this, &RootDialog::Start);
    connect(&m_root, &RootCommand::WrongPassword, this, [this] { Say(tr("The password is wrong, or you may not administer this computer.")); });
    connect(&m_root, &RootCommand::Finished, this, [this](int code) {
        if (code == 0)
            accept();
        else
            Say(tr("This did not work: %1").arg(QString::fromUtf8(m_root.Output()).trimmed()));
    });
}

void RootDialog::Start()
{
    SetBusy(true);
    if (m_goesOn)
        StartProgram();
    else
        m_root.Start(m_command, true, Password());
}

void RootDialog::StartProgram()
{
    m_program = std::make_unique<QProcess>();
    // sudo must not ask in a terminal.
    m_program->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    m_program->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    auto const failed = [this] {
        m_program->disconnect(this);
        m_program.release()->deleteLater();
        Say(tr("The password is wrong, or you may not administer this computer."));
    };
    connect(m_program.get(), &QProcess::finished, this, failed);
    connect(m_program.get(), &QProcess::errorOccurred, this, [failed](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            failed();
    });
    connect(m_program.get(), &QProcess::readyReadStandardOutput, this, [this] {
        if (!m_program->canReadLine() || m_program->readLine().trimmed() != "VITRE-STARTED")
            return;
        m_program->disconnect(this);
        accept();
    });
    auto command = m_command;
    if (RootCommand::NeedsPassword())
        command = QStringList { QStringLiteral("sudo"), QStringLiteral("-S"), QStringLiteral("-k"), QStringLiteral("-p"), QString(), QStringLiteral("--") } + command;
    auto const program = command.takeFirst();
    m_program->start(program, command);
    if (RootCommand::NeedsPassword()) {
        auto line = Password().toUtf8() + '\n';
        m_program->write(line);
        line.fill('x');
    }
}

void RootDialog::reject()
{
    // While sudo checks the password
    if (!m_root.IsRunning() && !m_program)
        QDialog::reject();
}

}

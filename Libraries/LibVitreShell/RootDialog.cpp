// SPDX-License-Identifier: BSD-2-Clause
#include "RootDialog.h"

#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QProcess>
#include <QVBoxLayout>

#include <unistd.h>

namespace Vitre {

bool RootDialog::Run(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command)
{
    if (::geteuid() != 0 && !RootCommand::HasSudo()) {
        QMessageBox::warning(parent, title, tr("This needs the program sudo, which is not installed. An administrator can run this instead:\n\n%1").arg(command.join(QLatin1Char(' '))));
        return false;
    }
    return RootDialog(parent, title, purpose, command).exec() == QDialog::Accepted;
}

std::unique_ptr<QProcess> RootDialog::Open(QWidget* parent, QString const& title, QString const& purpose, QStringList const& command)
{
    if (::geteuid() != 0 && !RootCommand::HasSudo()) {
        QMessageBox::warning(parent, title, tr("This needs the program sudo, which is not installed."));
        return {};
    }
    RootDialog dialog(parent, title, purpose, command);
    dialog.m_goesOn = true;
    return dialog.exec() == QDialog::Accepted ? std::move(dialog.m_program) : nullptr;
}

RootDialog::RootDialog(QWidget* parent, QString const& title, QString const& purpose, QStringList command)
    : QDialog(parent)
    , m_command(std::move(command))
    , m_message(new QLabel)
    , m_password(new QLineEdit)
    , m_ok(new QPushButton(tr("OK")))
{
    setWindowTitle(title);
    auto* icon = new QLabel;
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-password")).pixmap(32, 32));
    icon->setAlignment(Qt::AlignTop);
    auto* text = new QLabel(tr("To %1, type the password that you use to administer this computer. It is usually your own.").arg(purpose));
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setMinimumWidth(280);
    auto* label = new QLabel(tr("&Password:"));
    label->setBuddy(m_password);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setWordWrap(true);
    m_message->hide();
    auto* row = new QHBoxLayout;
    row->addWidget(label);
    row->addWidget(m_password, 1);
    auto* column = new QVBoxLayout;
    column->setSpacing(10);
    column->addWidget(text);
    column->addLayout(row);
    column->addWidget(m_message);
    auto* top = new QHBoxLayout;
    top->setSpacing(12);
    top->addWidget(icon);
    top->addLayout(column, 1);
    auto* cancel = new QPushButton(tr("Cancel"));
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    for (auto* button : { m_ok, cancel }) {
        button->setFixedSize(75, 23);
        button->setAutoDefault(false);
        buttons->addWidget(button);
    }
    m_ok->setDefault(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(14);
    layout->addLayout(top);
    layout->addLayout(buttons);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    m_password->setFocus();

    connect(m_ok, &QPushButton::clicked, this, &RootDialog::Start);
    connect(cancel, &QPushButton::clicked, this, &RootDialog::reject);
    connect(&m_root, &RootCommand::WrongPassword, this, [this] { Say(tr("The password is wrong, or you may not administer this computer.")); });
    connect(&m_root, &RootCommand::Finished, this, [this](int code) {
        if (code == 0)
            accept();
        else
            Say(tr("This did not work: %1").arg(QString::fromUtf8(m_root.Output()).trimmed()));
    });
    if (!RootCommand::NeedsPassword()) {
        label->hide();
        m_password->hide();
    }
}

void RootDialog::Start()
{
    m_ok->setEnabled(false);
    m_password->setEnabled(false);
    m_message->hide();
    if (m_goesOn)
        StartProgram();
    else
        m_root.Start(m_command, true, m_password->text());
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
        auto line = m_password->text().toUtf8() + '\n';
        m_program->write(line);
        line.fill('x');
    }
}

void RootDialog::Say(QString const& text)
{
    m_message->setText(text);
    m_message->show();
    m_ok->setEnabled(true);
    m_password->setEnabled(true);
    m_password->clear();
    m_password->setFocus();
}

void RootDialog::reject()
{
    // While sudo checks the password
    if (!m_root.IsRunning() && !m_program)
        QDialog::reject();
}

}

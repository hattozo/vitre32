// SPDX-License-Identifier: BSD-2-Clause
#include "LoginWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/StatusMessages.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCompleter>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace Vitre {

LoginWindow::LoginWindow(LogonClient& client, QList<Session> sessions, QStringList const& users, QString state, QStringList importCommand)
    : m_client(client)
    , m_sessions(std::move(sessions))
    , m_state(std::move(state))
    , m_importCommand(std::move(importCommand))
    , m_user(new QLineEdit)
    , m_password(new QLineEdit)
    , m_sessionLabel(new QLabel(tr("&Log on to:")))
    , m_session(new QComboBox)
    , m_importLabel(new QLabel(tr("Pictures:")))
    , m_import(new QPushButton(tr("&Import from ISO...")))
    , m_message(new QLabel)
    , m_ok(new QPushButton(tr("OK")))
    , m_cancel(new QPushButton(tr("Cancel")))
    , m_shutDown(new QPushButton(tr("&Shutdown...")))
    , m_options(new QPushButton)
{
    setWindowTitle(tr("Log On to %1").arg(QString::fromStdString(XdgPaths::EditionName()).section(QLatin1Char(' '), 0, 0)));
    MarkAsDialog(*this);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setContextMenuPolicy(Qt::NoContextMenu);
    m_user->setCompleter(new QCompleter(users, m_user));
    m_user->completer()->setCompletionMode(QCompleter::InlineCompletion);
    for (auto const& session : m_sessions)
        m_session->addItem(session.name);
    m_message->setWordWrap(true);
    m_message->setTextFormat(Qt::PlainText);
    m_message->hide();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(new Banner("LogonBanner"));
    auto* grid = new QGridLayout;
    grid->setContentsMargins(12, 14, 12, 12);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    grid->setColumnMinimumWidth(0, 82);
    grid->setColumnStretch(1, 1);
    int row = 0;
    auto* userLabel = new QLabel(tr("&User name:"));
    auto* passwordLabel = new QLabel(tr("&Password:"));
    for (auto const& [label, widget] : { std::pair<QLabel*, QWidget*> { userLabel, m_user }, { passwordLabel, m_password }, { m_sessionLabel, m_session } }) {
        label->setBuddy(widget);
        grid->addWidget(label, row, 0);
        grid->addWidget(widget, row++, 1);
    }
    m_import->setFixedHeight(23);
    m_import->setAutoDefault(false);
    grid->addWidget(m_importLabel, row, 0);
    grid->addWidget(m_import, row++, 1, Qt::AlignLeft);
    m_welcomeRow = row++;
    m_grid = grid;
    grid->addWidget(m_message, row++, 0, 1, 2);
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 6, 0, 0);
    buttons->setSpacing(6);
    buttons->addStretch(1);
    for (auto* button : { m_ok, m_cancel, m_shutDown, m_options }) {
        button->setFixedSize(75, 23);
        button->setAutoDefault(false);
        buttons->addWidget(button);
    }
    m_ok->setDefault(true);
    grid->addLayout(buttons, row, 0, 1, 2);
    layout->addLayout(grid);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    // Who was here last
    auto const last = ConfigFile::Load(m_state.toStdString()).value_or(ConfigFile {});
    m_user->setText(QString::fromStdString(last.Get("Last", "User").value_or(users.size() == 1 ? users.first().toStdString() : "")));
    for (int i = 0; i < m_sessions.size(); ++i) {
        if (m_sessions[i].id == QString::fromStdString(last.Get("Last", "Session").value_or("")))
            m_session->setCurrentIndex(i);
    }
    ShowOptions(m_session->currentIndex() > 0);
    (m_user->text().isEmpty() ? m_user : m_password)->setFocus();

    // As in Windows 2000, the window is there, but gray. Shift keeps it from going on.
    if (auto const user = client.Automatic(); !user.isEmpty() && !m_sessions.isEmpty()) {
        m_user->setText(user);
        SetBusy(true);
        QTimer::singleShot(400, this, [this] {
            if (QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier) {
                m_client.ForgetAutomatic();
                SetBusy(false);
                m_password->setFocus();
                return;
            }
            auto const& session = m_sessions[std::max(0, m_session->currentIndex())];
            m_client.LogInAutomatically(session.command, session.Environment());
        });
    }

    connect(m_ok, &QPushButton::clicked, this, &LoginWindow::Submit);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        m_client.Cancel();
        m_password->clear();
        m_message->hide();
        SetBusy(false);
    });
    connect(m_import, &QPushButton::clicked, this, &LoginWindow::Import);
    connect(m_shutDown, &QPushButton::clicked, this, [this] { ShutDown(this); });
    connect(m_options, &QPushButton::clicked, this, [this] { ShowOptions(m_session->isHidden()); });
    connect(&client, &LogonClient::Told, this, [this](QString const& text) {
        m_message->setText(text);
        m_message->show();
    });
    connect(&client, &LogonClient::Asked, this, [this](QString const& question, bool isSecret) {
        bool ok = false;
        auto const answer = QInputDialog::getText(this, windowTitle(), question, isSecret ? QLineEdit::Password : QLineEdit::Normal, {}, &ok);
        if (ok) {
            m_client.Answer(answer);
        } else {
            m_client.Cancel();
            SetBusy(false);
        }
    }, Qt::QueuedConnection);
    connect(&client, &LogonClient::Refused, this, [this] {
        SetBusy(false);
        QMessageBox::warning(this, tr("Logon Message"), tr("The system could not log you on. Make sure your User name is correct, then type your password again. Letters in passwords must be typed using the correct case."));
        m_password->clear();
        m_password->setFocus();
    }, Qt::QueuedConnection);
    connect(&client, &LogonClient::Failed, this, [this](QString const& why) {
        SetBusy(false);
        QMessageBox::critical(this, tr("Logon Message"), tr("You could not be logged on: %1").arg(why));
        m_password->clear();
        m_password->setFocus();
    }, Qt::QueuedConnection);
    connect(&client, &LogonClient::Started, this, [this] {
        ConfigFile state;
        state.Set("Last", "User", m_user->text().trimmed().toStdString());
        state.Set("Last", "Session", m_sessions.value(m_session->currentIndex()).id.toStdString());
        state.Save(m_state.toStdString());
        auto const leave = [this] {
            SetEnding(Ending::Frozen); // until the desktop is there
            QDialog::accept();
        };
        if (!StatusMessages::AreVerbose()) {
            leave();
            return;
        }
        auto* status = new StatusMessages::ClassicStatus;
        status->setParent(this, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
        status->setWindowTitle(tr("Please wait..."));
        status->setWindowModality(Qt::WindowModal);
        StatusMessages::Run(status, StatusMessages::LoggingOn(), [status](QString const& text) {
            status->SetText(text);
            status->show();
        }, leave);
    });
}

void LoginWindow::Submit()
{
    auto const user = m_user->text().trimmed();
    if (user.isEmpty()) {
        m_user->setFocus();
        return;
    }
    if (auto const running = SwitchUser::SessionOf(user); !running.isEmpty()) {
        m_password->clear();
        Return(running, this);
        return;
    }
    if (m_sessions.isEmpty()) {
        QMessageBox::critical(this, tr("Logon Message"), tr("There is no desktop to log on to. Its file belongs into wayland-sessions."));
        return;
    }
    auto const& session = m_sessions[std::max(0, m_session->currentIndex())];
    LogIn(session.command, session.Environment());
}

void LoginWindow::Import()
{
    if (m_user->text().trimmed().isEmpty() || m_password->text().isEmpty()) {
        m_message->setText(tr("Type your user name and password first. The wizard opens as you, so that it can find the ISO among your files."));
        m_message->show();
        (m_user->text().trimmed().isEmpty() ? m_user : m_password)->setFocus();
        return;
    }
    LogIn(m_importCommand, { QStringLiteral("XDG_SESSION_TYPE=wayland") });
}

void LoginWindow::LogIn(QStringList const& command, QStringList const& environment)
{
    m_message->hide();
    SetBusy(true);
    // Never null, which would mean that it was already used.
    m_client.LogIn(m_user->text().trimmed(), m_password->text().isNull() ? QStringLiteral("") : m_password->text(), command, environment);
}

void LoginWindow::SetBusy(bool busy)
{
    // PAM waits a moment after a wrong password.
    for (QWidget* widget : { static_cast<QWidget*>(m_user), static_cast<QWidget*>(m_password), static_cast<QWidget*>(m_session), static_cast<QWidget*>(m_import), static_cast<QWidget*>(m_ok), static_cast<QWidget*>(m_shutDown) })
        widget->setEnabled(!busy);
}

void LoginWindow::ShowOptions(bool show)
{
    m_sessionLabel->setVisible(show);
    m_session->setVisible(show);
    m_importLabel->setVisible(show && !m_importCommand.isEmpty());
    m_import->setVisible(show && !m_importCommand.isEmpty());
    if (m_welcome)
        m_welcome->setVisible(show);
    m_shutDown->setVisible(show);
    m_options->setText(show ? tr("&Options <<") : tr("&Options >>"));
}

void LoginWindow::OfferWelcome()
{
    m_welcome = new QPushButton(tr("Use the &Welcome screen"));
    m_welcome->setFixedHeight(23);
    m_welcome->setAutoDefault(false);
    m_grid->addWidget(m_welcome, m_welcomeRow, 1, Qt::AlignLeft);
    m_welcome->setVisible(!m_session->isHidden());
    connect(m_welcome, &QPushButton::clicked, this, &LoginWindow::WelcomeWanted);
}

void LoginWindow::ShutDown(QWidget* parent)
{
    QMessageBox question(QMessageBox::Question, tr("Shut Down"), tr("What do you want the computer to do?"), QMessageBox::NoButton, parent);
    if (SwitchUser::AreOthersLoggedOn())
        question.setInformativeText(tr("Other people are logged on to this computer. Shutting down Windows might cause them to lose data."));
    auto* off = question.addButton(tr("&Shut down"), QMessageBox::AcceptRole);
    auto* restart = question.addButton(tr("&Restart"), QMessageBox::AcceptRole);
    question.addButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != off && question.clickedButton() != restart)
        return;
    Power::Do(question.clickedButton() == restart ? Power::Action::Restart : Power::Action::ShutDown, parent);
}

void LoginWindow::Return(QString const& session, QWidget* parent)
{
    CloseCurtain(parent, [session, parent] {
        if (!SwitchUser::GoTo(session)) {
            OpenCurtain();
            QMessageBox::warning(parent, tr("Logon Message"), tr("The computer could not switch to that user."));
            return;
        }
        // One that was only started for this ends, and the first one waits for
        // whoever logs on next. Not before the other session is on the screen.
        if (qEnvironmentVariableIsSet("VITRE_SECOND_LOGIN"))
            QTimer::singleShot(1500, qApp, [] { QCoreApplication::exit(0); });
    });
}

void LoginWindow::closeEvent(QCloseEvent* event) { event->ignore(); }

void LoginWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        m_cancel->click();
    else
        QDialog::keyPressEvent(event);
}

}

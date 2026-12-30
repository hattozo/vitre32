// SPDX-License-Identifier: BSD-2-Clause
#include "VistaWindow.h"
#include "LoginWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/StatusMessages.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreWayland/ShellClient.h>

#include <QActionGroup>
#include <QCloseEvent>
#include <QInputDialog>
#include <QMenu>
#include <QTimer>

#include <algorithm>

namespace Vitre {

VistaWindow::VistaWindow(LogonClient& client, QList<Session> sessions, QStringList const& users, QString state, QStringList importCommand)
    : m_client(client)
    , m_sessions(std::move(sessions))
    , m_state(std::move(state))
    , m_importCommand(std::move(importCommand))
{
    setWindowTitle(tr("Windows Logon"));
    for (auto const& user : users)
        m_people << Person { user, { UserName(user), UserPicture(user, 126), {} }, {} };

    // Who was here last
    auto const last = ConfigFile::Load(m_state.toStdString()).value_or(ConfigFile {});
    for (int i = 0; i < m_sessions.size(); ++i) {
        if (m_sessions[i].id == QString::fromStdString(last.Get("Last", "Session").value_or("")))
            m_session = i;
    }
    for (int i = 0; i < m_people.size(); ++i) {
        if (m_people[i].id == QString::fromStdString(last.Get("Last", "User").value_or("")))
            m_chosen = i;
    }
    FillOptions();
    SetPower(true);
    UpdateRunning();
    SwitchUser::Watch(this, SLOT(UpdateRunning()));
    // Alone, nobody has to be chosen.
    if (!client.Automatic().isEmpty()) {
        // As if somebody had just typed it. Whoever holds Shift comes to the usual screen.
        ShowStatus(tr("Welcome"));
        QTimer::singleShot(400, this, &VistaWindow::LogOnAutomatically);
    } else if (m_people.size() == 1 && !m_client.HasNoPassword(m_people[0].id)) {
        m_chosen = 0;
        Ask();
    } else {
        ShowEverybody();
    }

    connect(&client, &LogonClient::FoundBlank, this, [this] {
        if (m_people.size() == 1 && m_chosen == 0 && !m_client.IsBusy() && m_client.Automatic().isEmpty())
            ShowEverybody(); // in place of the field for the password
    });
    client.LookForPasswords(users);
    connect(this, &LogonView::UserChosen, this, &VistaWindow::Choose);
    connect(this, &LogonView::PasswordEntered, this, &VistaWindow::Submit);
    connect(this, &LogonView::Canceled, this, [this] {
        m_client.Cancel();
        if (m_people.size() != 1 || m_chosen < 0 || m_client.HasNoPassword(m_people[0].id))
            ShowEverybody();
    });
    connect(this, &LogonView::MessageClosed, this, &VistaWindow::Ask);
    connect(this, &LogonView::PowerChosen, this, [this](Power::Action action) {
        if (action == Power::Action::StandBy || action == Power::Action::Hibernate) {
            Power::Do(action, this);
            return;
        }
        ShowStatus(action == Power::Action::Restart ? tr("Restarting...") : tr("Shutting down..."));
        if (StatusMessages::AreVerbose())
            new StatusMessages::StoppingServices(this, [this](QString const& text) { ShowStatus(text); });
        QTimer::singleShot(800, this, [this, action] { Power::Do(action, this, [this] { ShowEverybody(); }); });
    });
    connect(&client, &LogonClient::Told, this, [this](QString const& text) { m_told = text; });
    connect(&client, &LogonClient::Asked, this, [this](QString const& question, bool isSecret) {
        bool ok = false;
        auto const answer = QInputDialog::getText(this, windowTitle(), question, isSecret ? QLineEdit::Password : QLineEdit::Normal, {}, &ok);
        if (ok) {
            m_client.Answer(answer);
        } else {
            m_client.Cancel();
            Ask();
        }
    }, Qt::QueuedConnection);
    connect(&client, &LogonClient::Refused, this, [this] { Refuse(tr("The user name or password is incorrect."), true); }, Qt::QueuedConnection);
    connect(&client, &LogonClient::Failed, this, [this](QString const& why) { Refuse(tr("You could not be logged on: %1").arg(why), true); }, Qt::QueuedConnection);
    connect(&client, &LogonClient::Started, this, [this] {
        if (!m_isImporting) {
            // Those of the last time stay, such as of the orb.
            auto remembered = ConfigFile::Load(m_state.toStdString()).value_or(ConfigFile {});
            remembered.Set("Last", "User", (m_chosen >= 0 ? m_people[m_chosen].id : m_typed).toStdString());
            remembered.Set("Last", "Session", m_sessions.value(m_session).id.toStdString());
            remembered.Save(m_state.toStdString());
        }
        // The session starts once this one has ended, and goes on with this picture until its
        // desktop is there, however long that takes. The desktops of others are dark first.
        auto const leave = [this] {
            auto const freeze = [this] {
                SetEnding(Ending::Frozen);
                Q_EMIT LoggedOn();
            };
            if (!m_isImporting && m_sessions.value(m_session).id.startsWith(QLatin1String("Vitre32"))) {
                LeaveToSession(std::exchange(m_owesSound, false));
                freeze();
            } else {
                CloseCurtain(this, freeze);
            }
        };
        if (StatusMessages::AreVerbose()) {
            StatusMessages::Run(this, StatusMessages::LoggingOn(), [this](QString const& text) { ShowStatus(text); }, leave);
            return;
        }
        ShowStatus(tr("Welcome"));
        QTimer::singleShot(m_isImporting ? 1200 : 150, this, leave); // once it can be seen
    });
}

void VistaWindow::FillOptions()
{
    auto& menu = Options();
    if (m_sessions.size() > 1) {
        auto* title = menu.addAction(tr("Log on to"));
        title->setEnabled(false);
        auto* group = new QActionGroup(this);
        for (int i = 0; i < m_sessions.size(); ++i) {
            auto* action = menu.addAction(QString(m_sessions[i].name).replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, i] { m_session = i; });
            action->setCheckable(true);
            action->setChecked(i == m_session);
            group->addAction(action);
        }
        menu.addSeparator();
    }
    menu.addAction(tr("Other &User..."), this, [this] {
        m_chosen = -1;
        m_typed.clear();
        ShowPassword({}, m_people.isEmpty() ? QString() : tr("S&witch User"));
    });
    if (!m_importCommand.isEmpty()) {
        menu.addAction(tr("&Import from ISO..."), this, [this] {
            // That runs as whoever is chosen, so it needs the password first.
            m_isImporting = true;
            if (m_chosen < 0 && !m_people.isEmpty())
                m_chosen = 0;
            Ask();
        });
    }
}

void VistaWindow::ShowEverybody()
{
    m_isImporting = false;
    if (m_people.isEmpty()) {
        m_chosen = -1;
        ShowPassword({}, {});
        return;
    }
    QList<User> all;
    for (auto const& person : m_people)
        all << person.shown;
    ShowUsers(all, std::max(0, m_chosen));
}

void VistaWindow::LogOnAutomatically()
{
    auto const user = m_client.Automatic();
    m_chosen = -1;
    for (int i = 0; i < m_people.size(); ++i)
        m_chosen = m_people[i].id == user ? i : m_chosen;
    m_typed = user;
    if (m_sessions.isEmpty() || (QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier)) {
        m_client.ForgetAutomatic();
        PayStartSound();
        ShowEverybody();
        return;
    }
    auto const& session = m_sessions[m_session];
    if (!session.id.startsWith(QLatin1String("Vitre32")))
        PayStartSound(); // other desktops know nothing of it
    m_client.LogInAutomatically(session.command, session.Environment());
}

void VistaWindow::Ask()
{
    if (m_chosen < 0) {
        ShowPassword({}, m_people.isEmpty() ? QString() : tr("S&witch User"));
        return;
    }
    auto shown = m_people[m_chosen].shown;
    if (m_isImporting)
        shown.state = tr("Password to import from an ISO");
    ShowPassword(shown, m_people.size() > 1 || m_isImporting ? (m_isImporting ? tr("Cancel") : tr("S&witch User")) : QString());
}

void VistaWindow::UpdateRunning()
{
    for (auto& person : m_people) {
        person.session = SwitchUser::SessionOf(person.id);
        person.shown.state = person.session.isEmpty() ? QString() : tr("Logged on");
    }
}

void VistaWindow::Choose(int index)
{
    m_chosen = index;
    UpdateRunning();
    // The password of a session that is there is asked for by its locked screen.
    if (auto const session = m_people[index].session; !session.isEmpty())
        LoginWindow::Return(session, this);
    else if (m_client.HasNoPassword(m_people[index].id) && !m_isImporting)
        Submit();
    else
        Ask();
}

void VistaWindow::Submit()
{
    if (m_client.IsBusy())
        return;
    if (m_chosen < 0)
        m_typed = TypedName();
    if (m_isImporting) {
        LogIn(m_importCommand, { QStringLiteral("XDG_SESSION_TYPE=wayland") });
        return;
    }
    if (m_sessions.isEmpty()) {
        Refuse(tr("There is no desktop to log on to. Its file belongs into wayland-sessions."), true);
        return;
    }
    UpdateRunning();
    if (m_chosen >= 0 && !m_people[m_chosen].session.isEmpty()) {
        LoginWindow::Return(m_people[m_chosen].session, this);
        return;
    }
    auto const& session = m_sessions[m_session];
    LogIn(session.command, session.Environment());
}

void VistaWindow::LogIn(QStringList const& command, QStringList const& environment)
{
    // Never null, which would mean that it was already used.
    auto const password = Password().isNull() ? QStringLiteral("") : Password();
    m_told.clear();
    ShowStatus(tr("Please wait...")); // PAM takes a moment after a wrong password
    m_client.LogIn(m_chosen >= 0 ? m_people[m_chosen].id : m_typed, password, command, environment);
}

void VistaWindow::Refuse(QString const& why, bool isError)
{
    PayStartSound();
    // What PAM says is about the same, such as how long an account is blocked.
    ShowMessage(m_told.isEmpty() ? why : why + QLatin1Char('\n') + m_told, isError);
}

void VistaWindow::closeEvent(QCloseEvent* event) { event->ignore(); }

}

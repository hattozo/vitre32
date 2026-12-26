// SPDX-License-Identifier: BSD-2-Clause
#include "SessionEnd.h"
#include "CoverScreen.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreShell/LogonView.h>
#include <LibVitreShell/StartSound.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDBusConnection>
#include <QDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace Vitre {

static QPointer<SessionEnd> s_running;
static constexpr int s_interval = 100;
static constexpr int s_patience = 50; // looks until the user is asked

void SessionEnd::Start(ShellClient& shell, std::optional<Power::Action> action)
{
    // Once the screen with the question is gone
    QTimer::singleShot(0, qApp, [&shell, action] {
        if (s_running)
            return;
        if (action && SwitchUser::AreOthersLoggedOn()
            && QMessageBox::warning(nullptr, tr("Shut Down Windows"), tr("Other people are logged on to this computer. Shutting down Windows might cause them to lose data.\n\nDo you want to continue shutting down?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        s_running = new SessionEnd(shell, action);
    });
}

SessionEnd::SessionEnd(ShellClient& shell, std::optional<Power::Action> action)
    : QObject(qApp)
    , m_shell(shell)
    , m_action(action)
{
    CloseWindows();
    connect(&m_timer, &QTimer::timeout, this, &SessionEnd::Look);
    m_timer.start(s_interval);
}

static QList<ShellWindow*> OpenWindows(ShellClient& shell)
{
    auto windows = shell.Windows();
    // Those of the taskbar, such as our own question
    windows.removeIf([](auto const* window) { return window->AppId() == QGuiApplication::desktopFileName(); });
    return windows;
}

void SessionEnd::CloseWindows()
{
    for (auto* window : OpenWindows(m_shell))
        window->Close();
}

// Programs may ask whether to save something, and need time to do so.
void SessionEnd::Look()
{
    auto const windows = OpenWindows(m_shell);
    if (windows.isEmpty()) {
        m_timer.stop();
        Finish();
        return;
    }
    if (++m_looks == s_patience) {
        QStringList names;
        for (auto const* window : windows)
            names << window->Title();
        Ask(names);
    }
}

void SessionEnd::Ask(QStringList const& names)
{
    auto* dialog = new QDialog;
    m_question = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(m_action ? tr("Shut Down Windows") : tr("Log Off Windows"));
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(12);
    auto shown = names.mid(0, 8);
    if (shown.size() < names.size())
        shown << QStringLiteral("...");
    for (auto const& text : { tr("These programs are still open:"), shown.join(QLatin1Char('\n')), tr("They may be waiting for an answer from you. If you choose to end them now, you will lose any unsaved data.") }) {
        auto* label = new QLabel(text);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setFixedWidth(320);
        layout->addWidget(label);
    }
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    auto* end = new QPushButton(tr("&End Now"));
    auto* cancel = new QPushButton(tr("Cancel"));
    for (auto* button : { end, cancel }) {
        button->setFixedSize(75, 23);
        row->addWidget(button);
    }
    layout->addLayout(row);
    cancel->setDefault(true);
    cancel->setFocus();
    connect(end, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(dialog, &QDialog::accepted, this, [this] {
        m_timer.stop();
        Finish();
    });
    connect(dialog, &QDialog::rejected, this, [this] {
        m_timer.stop();
        deleteLater();
    });
    layout->setSizeConstraint(QLayout::SetFixedSize);
    MarkAsDialog(*dialog);
    dialog->show();
}

void SessionEnd::Finish()
{
    if (m_question) {
        m_question->disconnect(this);
        m_question->close();
    }
    StartSound::Remember();
    // Windows Vista has nothing but the wallpaper, too, until the sound is over.
    bool const isWelcome = !LogonView::IsAvailable() && Welcome::IsWanted() && CoverScreen::OpenStatus(m_action ? tr("Windows is shutting down...") : tr("Logging off..."));
    if (!isWelcome)
        SetEnding(Ending::Hidden);
    Say(isWelcome);
}

// The whole sound, as nothing plays any more once the system goes down
void SessionEnd::Say(bool isScreenShown)
{
    auto const* event = !m_action && Sound::FileFor("WindowsLogoff", Sound::CurrentScheme()) ? "WindowsLogoff" : "SystemExit"; // Windows 2000 has only one
    // Not before the screen is there
    QTimer::singleShot(150, this, [this, event, isScreenShown] {
        auto const wait = std::max(Sound::PlayAtEnd(event), std::chrono::milliseconds(isScreenShown ? 1000 : 0));
        QTimer::singleShot(wait, this, LogonView::IsAvailable() ? &SessionEnd::TurnDark : &SessionEnd::Leave);
    });
}

// In Windows Vista, each screen turns dark before the next one appears.
void SessionEnd::TurnDark()
{
    CloseCurtain(this, [this] {
        // The next session begins dark.
        if (!m_action) {
            Leave();
            return;
        }
        // What says that the computer shuts down stays until it is off.
        CoverScreen::OpenStatus(*m_action == Power::Action::Restart ? tr("Restarting...") : tr("Shutting down..."));
        SetEnding(Ending::None); // it covers everything
        OpenCurtain();
        QTimer::singleShot(1200, this, &SessionEnd::Leave);
    });
}

void SessionEnd::Leave()
{
    // This picture stays until something else has the screen.
    SetEnding(Ending::Frozen);
    if (!m_action)
        m_shell.LogOut();
    else
        Power::Do(*m_action, nullptr, [this] { GoBack(); });
}

SessionService::SessionService(ShellClient& shell)
    : m_shell(shell)
{
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/Session"), this, QDBusConnection::ExportAllSlots);
}

void SessionService::LogOff() { SessionEnd::Start(m_shell, {}); }

void SessionEnd::GoBack()
{
    SetEnding(Ending::None);
    if (auto* screen = CoverScreen::Current())
        screen->close();
    deleteLater();
}

}

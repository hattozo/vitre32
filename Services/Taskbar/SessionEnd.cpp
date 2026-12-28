// SPDX-License-Identifier: BSD-2-Clause
#include "SessionEnd.h"

#include <LibVitreShell/Restrictions.h>
#include "ClosingView.h"
#include "CoverScreen.h"
#include "StatusNotifier.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/LogonView.h>
#include <LibVitreShell/StartSound.h>
#include <LibVitreShell/StatusMessages.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreShell/Welcome.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDBusConnection>
#include <QDialog>
#include <QFile>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <csignal>

namespace Vitre {

static QPointer<SessionEnd> s_running;
static constexpr int s_interval = 100;
static constexpr int s_patience = 50; // looks until the user is asked
static constexpr int s_forceLooks = 20;

void SessionEnd::Start(ShellClient& shell, std::optional<Power::Action> action)
{
    // Once the screen with the question is gone
    QTimer::singleShot(0, qApp, [&shell, action] {
        if (s_running || Restrictions::Refuses(action ? "NoShutDown" : "NoLogOff"))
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

static bool HasNewScreen() { return XdgPaths::IsSince("Vista") && LogonView::IsAvailable(); }

// Whether it is still there. One that has ended but that nobody has asked about counts as gone.
static bool IsRunning(qint64 process)
{
    if (::kill(pid_t(process), 0) != 0)
        return false;
    QFile status(QStringLiteral("/proc/%1/stat").arg(process));
    return !status.open(QIODevice::ReadOnly) || !QString::fromUtf8(status.readAll()).section(QLatin1Char(')'), -1).startsWith(QLatin1String(" Z"));
}

// Programs may ask whether to save something, and need time to do so.
void SessionEnd::Look()
{
    auto const windows = OpenWindows(m_shell);
    if (HasNewScreen()) {
        if (windows.isEmpty() && !m_isInBackground) {
            m_isInBackground = true;
            m_looks = 0;
            CloseBackground();
        }
        m_background.removeIf([](Background const& program) { return !IsRunning(program.process); });
        if (windows.isEmpty() && m_background.isEmpty()) {
            m_timer.stop();
            Finish();
            return;
        }
        ++m_looks;
        if (m_isForced) {
            // What can't be ended goes down with the session.
            if (m_looks > s_forceLooks) {
                m_timer.stop();
                Finish();
            }
        } else if (m_looks >= s_patience) {
            ShowPrograms();
        }
        return;
    }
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

void SessionEnd::ShowPrograms()
{
    if (!m_view) {
        // Something else may cover the screen, such as the one of Ctrl+Alt+Del.
        auto* screen = CoverScreen::Open(CoverScreen::Background::Dimmed, QStringLiteral("closing"));
        if (!screen)
            return;
        m_view = new ClosingView(m_action);
        screen->SetContent(m_view);
        connect(m_view, &ClosingView::Forced, this, &SessionEnd::EndByForce);
        connect(m_view, &ClosingView::Canceled, this, &SessionEnd::Cancel);
    }
    QList<ClosingView::Program> programs;
    auto windows = OpenWindows(m_shell);
    // Its question is not another program, unless nothing else is left of it.
    if (std::ranges::any_of(windows, [](auto const* window) { return !window->IsDialog(); }))
        windows.removeIf([](auto const* window) { return window->IsDialog(); });
    for (auto const* window : std::as_const(windows))
        programs << ClosingView::Program { QString(window->Title()).remove(QChar(0x2060)).remove(QChar(0x200b)), m_launcher.IconForWindow(window->AppId(), window->Icon()), true };
    bool const areInBackground = programs.isEmpty();
    for (auto const& program : std::as_const(m_background))
        programs << ClosingView::Program { program.name, program.icon, true };
    m_view->SetPrograms(programs, areInBackground);
}

// A program such as a messenger only hides when its window is closed. Its icon in the tray
// says that it is there. They end as at the end of any session, and may save something.
void SessionEnd::CloseBackground()
{
    for (auto const* item : StatusNotifierHost::Instance().Items()) {
        auto const process = qint64(item->Process());
        if (process <= 1 || process == QCoreApplication::applicationPid() || std::ranges::any_of(m_background, [&](auto const& other) { return other.process == process; }))
            continue;
        m_background << Background { process, item->ToolTip().isEmpty() ? item->Program() : item->ToolTip(), item->Icon() };
        ::kill(pid_t(process), SIGTERM);
    }
}

void SessionEnd::EndByForce()
{
    m_isForced = true;
    m_looks = 0;
    for (auto* window : OpenWindows(m_shell))
        window->Kill();
    for (auto const& program : std::as_const(m_background))
        ::kill(pid_t(program.process), SIGKILL);
}

void SessionEnd::Cancel()
{
    m_timer.stop();
    if (auto* screen = CoverScreen::Current(); screen && m_view)
        screen->close();
    deleteLater();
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
    if (auto* screen = CoverScreen::Current(); screen && m_view) {
        // At once, as the wallpaper has to be there before the sound.
        m_view->disconnect(this);
        delete screen;
    }
    if (StatusMessages::AreVerbose()) {
        FinishVerbosely();
        return;
    }
    StartSound::Remember();
    // Windows Vista has nothing but the wallpaper, too, until the sound is over.
    bool const isWelcome = !LogonView::IsAvailable() && Welcome::IsWanted() && CoverScreen::OpenStatus(m_action ? tr("Windows is shutting down...") : tr("Saving your settings..."));
    if (!isWelcome)
        SetEnding(Ending::Hidden);
    Say(isWelcome);
}

void SessionEnd::FinishVerbosely()
{
    auto const show = [this](QString const& text) { TellStatus(text); };
    StatusMessages::Run(this, StatusMessages::SavingSettings(), show, [this, show] {
        StartSound::Remember();
        show(StatusMessages::PlayingSound(m_action.has_value()));
        auto const* event = !m_action && Sound::FileFor("WindowsLogoff", Sound::CurrentScheme()) ? "WindowsLogoff" : "SystemExit";
        QTimer::singleShot(std::max(Sound::PlayAtEnd(event), std::chrono::milliseconds(700)), this, [this, show] {
            if (!m_action) {
                LogonView::IsAvailable() ? TurnDark() : Leave();
                return;
            }
            StatusMessages::Run(this, StatusMessages::ShuttingDown(), show, [this] {
                // From here on, the picture has to outlast this program.
                m_isLeaving = true;
                new StatusMessages::StoppingServices(this, [this](QString const& text) { TellStatus(text); });
                Leave();
            });
        });
    });
}

void SessionEnd::TellStatus(QString const& text)
{
    if (m_isLeaving)
        SetEnding(Ending::None);
    CoverScreen::OpenVerbose(text);
    if (m_isLeaving)
        QTimer::singleShot(60, this, [] { SetEnding(Ending::Frozen); });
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

void SessionService::ShutDown(bool restart) { SessionEnd::Start(m_shell, restart ? Power::Action::Restart : Power::Action::ShutDown); }

void SessionEnd::GoBack()
{
    m_isLeaving = false;
    SetEnding(Ending::None);
    if (auto* screen = CoverScreen::Current())
        screen->close();
    deleteLater();
}

}

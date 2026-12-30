// SPDX-License-Identifier: BSD-2-Clause
#include "SecurityWindow.h"
#include "SessionEnd.h"

#include "CoverScreen.h"
#include "ShutDownWindow.h"

#include <LibVitreCore/Policy.h>
#include <LibVitreShell/PasswordChanger.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/LogonView.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSysInfo>
#include <QTimer>

#include <functional>
#include <memory>
#include <utility>

#include <pwd.h>
#include <unistd.h>

namespace Vitre {

namespace {

// All positions below are those of the real windows.

QString Computer() { return QSysInfo::machineHostName().section(QLatin1Char('.'), 0, 0).toUpper(); }

QString LoginName()
{
    auto const* user = ::getpwuid(::getuid());
    return user ? QString::fromLocal8Bit(user->pw_name) : QString::number(::getuid());
}

QString FullName()
{
    auto const* user = ::getpwuid(::getuid());
    auto const name = user ? QString::fromLocal8Bit(user->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed() : QString();
    return name.isEmpty() || name.contains(QLatin1Char('&')) ? LoginName() : name;
}

// SessionManager tells when that was, as the taskbar may have started later.
QString LogonDate()
{
    bool ok = false;
    auto const seconds = qEnvironmentVariable("VITRE_SESSION_START").toLongLong(&ok);
    if (!ok)
        return {};
    QLocale const locale;
    auto date = locale.dateFormat(QLocale::ShortFormat);
    if (!date.contains(QLatin1String("yyyy")))
        date.replace(QLatin1String("yy"), QLatin1String("yyyy"));
    auto time = locale.timeFormat(QLocale::LongFormat);
    time = time.remove(QLatin1Char('t')).trimmed(); // the time zone
    return locale.toString(QDateTime::fromSecsSinceEpoch(seconds), date + QLatin1Char(' ') + time);
}

class LogOffWindow final : public CoverWindow {
public:
    explicit LogOffWindow(ShellClient& shell)
        : CoverWindow(tr("Log Off Windows"), { 282, 98 }, true)
    {
        auto* icon = new QLabel(Content());
        icon->setPixmap(QIcon::fromTheme(QStringLiteral("system-log-out")).pixmap(32, 32));
        icon->move(21, 19);
        auto* text = new QLabel(tr("Are you sure you want to log off?"), Content());
        text->move(53, 26);
        auto* yes = new QPushButton(tr("&Yes"), Content());
        yes->setGeometry(62, 63, 75, 23);
        yes->setDefault(true);
        auto* no = new QPushButton(tr("&No"), Content());
        no->setGeometry(143, 63, 75, 23);
        connect(yes, &QPushButton::clicked, this, [this, &shell] {
            SessionEnd::Start(shell, {});
            Screen().close();
        });
        connect(no, &QPushButton::clicked, this, &LogOffWindow::Leave);
        // Not in the original
        if (SwitchUser::IsAvailable()) {
            yes->move(12, 63);
            no->move(93, 63);
            auto* leave = new QPushButton(tr("&Switch User"), Content());
            leave->setGeometry(174, 63, 96, 23);
            connect(leave, &QPushButton::clicked, this, [this] {
                SwitchUser::LockAndLeave();
                Screen().close();
            });
        }
        yes->setFocus();
    }
};

class PasswordWindow final : public CoverWindow {
public:
    PasswordWindow()
        : CoverWindow(tr("Change Password"), { 411, 262 }, false)
    {
        (new Banner("ShutDownBanner"))->setParent(Content());
        auto* user = new QLineEdit(LoginName());
        auto* where = new QComboBox;
        where->addItem(tr("%1 (this computer)").arg(Computer()));
        struct Row {
            QString text;
            QWidget* widget;
            int labelY;
            int y;
        };
        for (auto const& [text, widget, labelY, y] : { Row { tr("&User name:"), user, 92, 88 }, { tr("&Log on to:"), where, 119, 114 },
                 { tr("&Old Password:"), m_old, 147, 142 }, { tr("&New Password:"), m_new, 173, 170 }, { tr("&Confirm New Password:"), m_again, 199, 196 } }) {
            auto* label = new QLabel(text, Content());
            label->move(11, labelY);
            widget->setParent(Content());
            widget->setGeometry(135, y, 191, widget == where ? 21 : 20);
            label->setBuddy(widget);
        }
        // Only one's own.
        user->setReadOnly(true);
        user->setFocusPolicy(Qt::NoFocus);
        for (auto* edit : { m_old, m_new, m_again }) {
            edit->setEchoMode(QLineEdit::Password);
            edit->setContextMenuPolicy(Qt::NoContextMenu);
        }
        m_ok->setParent(Content());
        m_ok->setGeometry(245, 228, 75, 23);
        m_ok->setDefault(true);
        auto* cancel = new QPushButton(tr("Cancel"), Content());
        cancel->setGeometry(326, 228, 75, 23);
        connect(m_ok, &QPushButton::clicked, this, &PasswordWindow::Accept);
        connect(cancel, &QPushButton::clicked, this, &PasswordWindow::Leave);
        connect(&m_changer, &PasswordChanger::Changed, this, [this] {
            // Takes the place of this window.
            auto& screen = Screen();
            Leave();
            screen.Tell(tr("Change Password"), tr("Your password has been changed."), false);
        });
        connect(&m_changer, &PasswordChanger::OldIsWrong, this, [this] { Refuse(tr("The old password is incorrect. Letters in passwords must be typed using the correct case."), m_old); });
        connect(&m_changer, &PasswordChanger::Failed, this, [this](QString const& why) {
            auto const text = tr("Your password could not be changed.");
            Refuse(why.isEmpty() ? text : text + QStringLiteral("\n\n") + why, m_new);
        });
        m_old->setFocus();
    }

private:
    void Accept()
    {
        if (m_new->text() != m_again->text()) {
            Refuse(tr("The passwords you typed do not match. Type the new password in both text boxes."), m_new);
            return;
        }
        if (m_new->text().isEmpty()) {
            Refuse(tr("The new password can't be empty."), m_new);
            return;
        }
        SetBusy(true);
        m_changer.Start(m_old->text(), m_new->text());
    }
    void SetBusy(bool busy)
    {
        for (QWidget* widget : { static_cast<QWidget*>(m_old), static_cast<QWidget*>(m_new), static_cast<QWidget*>(m_again), static_cast<QWidget*>(m_ok) })
            widget->setEnabled(!busy);
    }
    void Refuse(QString const& why, QLineEdit* next)
    {
        SetBusy(false);
        if (next == m_old)
            m_old->clear();
        m_new->clear();
        m_again->clear();
        next->setFocus();
        Screen().Tell(tr("Change Password"), why, true);
    }

    QLineEdit* m_old { new QLineEdit };
    QLineEdit* m_new { new QLineEdit };
    QLineEdit* m_again { new QLineEdit };
    QPushButton* m_ok { new QPushButton(tr("OK")) };
    PasswordChanger m_changer;
};

class SecurityWindow final : public CoverWindow {
public:
    explicit SecurityWindow(ShellClient& shell)
        : CoverWindow(tr("Windows Security"), { 411, 270 }, false)
    {
        (new Banner("ShutDownBanner"))->setParent(Content());
        auto* group = new QGroupBox(tr("Logon Information"), Content());
        group->setGeometry(11, 88, 390, 85);
        auto const label = [this](QString const& text, int x, int y) {
            auto* result = new QLabel(text, Content());
            result->setTextFormat(Qt::PlainText);
            result->move(x, y);
        };
        label(tr("%1 is logged on as %2\\%3.").arg(FullName(), Computer(), LoginName()), 23, 108);
        if (auto const date = LogonDate(); !date.isEmpty()) {
            label(tr("Logon Date:"), 23, 142);
            label(date, 105, 142);
        }
        label(tr("Use the Task Manager to close an application that is not responding."), 11, 183);
        auto const button = [this](QString const& text, int x, int y, auto action) {
            auto* result = new QPushButton(text, Content());
            result->setGeometry(x, y, 126, 23);
            connect(result, &QPushButton::clicked, this, action);
            return result;
        };
        auto* lock = button(tr("Loc&k Computer"), 11, 207, [this, &shell] {
            shell.Lock();
            Leave();
        });
        lock->setEnabled(!Policy::IsEnabled("NoLock"));
        button(tr("&Log Off..."), 143, 207, [this, &shell] { Screen().Push(new LogOffWindow(shell)); })->setEnabled(!Policy::IsEnabled("NoLogOff"));
        button(tr("&Shut Down..."), 275, 207, [this, &shell] { Screen().Push(new ShutDownWindow(shell)); })->setEnabled(!Policy::IsEnabled("NoShutDown"));
        button(tr("&Change Password..."), 11, 236, [this] { Screen().Push(new PasswordWindow); })->setEnabled(!Policy::IsEnabled("NoPasswordChange"));
        auto* manager = button(tr("&Task Manager"), 143, 236, [this] {
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SystemMonitor") });
            Leave();
        });
        manager->setEnabled(!Policy::IsEnabled("NoTaskManager"));
        button(tr("Cancel"), 275, 236, [this] { Leave(); });
        lock->setDefault(true);
        lock->setFocus();
    }
};

}

// What Windows Vista has instead: a list on the logon screen, which by the user's
// wish comes and goes at once.
static void ShowSecurityScreen(ShellClient& shell)
{
    auto* screen = CoverScreen::Open(CoverScreen::Background::Logon, QStringLiteral("security"));
    if (!screen)
        return;
    auto* view = screen->View();
    auto* changer = new PasswordChanger(view);
    auto const showList = [view] { view->ShowSecurity(SwitchUser::IsAvailable()); };
    // Goes back to the desktop, and then does something there.
    auto const leave = [screen](std::function<void()> then = {}) {
        screen->close();
        if (then)
            QTimer::singleShot(0, qApp, then);
    };
    auto const askPasswords = [view] { view->ShowChange({ UserName(), UserPicture({}, 126), {} }); };
    view->SetPower(!Policy::IsEnabled("NoShutDown"));
    showList();
    using Choice = LogonView::Choice;
    QObject::connect(view, &LogonView::Chosen, screen, [=, &shell](Choice choice) {
        switch (choice) {
        case Choice::Lock:
            // Until the lock is there, nobody is to see the desktop.
            shell.Lock();
            QTimer::singleShot(1500, screen, &QWidget::close);
            break;
        case Choice::SwitchUser:
            SwitchUser::LockAndLeave();
            QTimer::singleShot(1500, screen, &QWidget::close);
            break;
        case Choice::LogOff:
            leave([&shell] { SessionEnd::Start(shell, {}); });
            break;
        case Choice::ChangePassword:
            askPasswords();
            break;
        case Choice::TaskManager:
            leave([] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/SystemMonitor") }); });
            break;
        }
    });
    // From the passwords back to the list, and from there to the desktop
    auto const isChanging = std::make_shared<bool>(false);
    QObject::connect(view, &LogonView::Chosen, screen, [isChanging](Choice choice) { *isChanging = choice == Choice::ChangePassword; });
    QObject::connect(view, &LogonView::Canceled, screen, [=] {
        if (std::exchange(*isChanging, false))
            showList();
        else
            leave();
    });
    QObject::connect(view, &LogonView::PasswordsEntered, screen, [=](QString const& old, QString const& wanted, QString const& again) {
        if (wanted != again) {
            view->ShowMessage(QCoreApplication::translate("Vitre::SecurityScreen", "The passwords you entered did not match."), true);
        } else if (wanted.isEmpty()) {
            view->ShowMessage(QCoreApplication::translate("Vitre::SecurityScreen", "The new password can't be empty."), true);
        } else {
            view->ShowStatus(QCoreApplication::translate("Vitre::SecurityScreen", "Changing password..."));
            changer->Start(old, wanted);
        }
    });
    QObject::connect(view, &LogonView::MessageClosed, screen, [=] {
        if (*isChanging)
            askPasswords();
        else
            leave();
    });
    QObject::connect(changer, &PasswordChanger::Changed, screen, [=] {
        *isChanging = false;
        view->ShowMessage(QCoreApplication::translate("Vitre::SecurityScreen", "Your password has been changed."), false);
    });
    QObject::connect(changer, &PasswordChanger::OldIsWrong, screen, [=] { view->ShowMessage(QCoreApplication::translate("Vitre::SecurityScreen", "The user name or password is incorrect."), true); });
    QObject::connect(changer, &PasswordChanger::Failed, screen, [=](QString const& why) {
        auto const text = QCoreApplication::translate("Vitre::SecurityScreen", "Your password could not be changed.");
        view->ShowMessage(why.isEmpty() ? text : text + QLatin1Char('\n') + why, true);
    });
    QObject::connect(view, &LogonView::PowerChosen, screen, [=, &shell](Power::Action action) {
        if (action == Power::Action::StandBy || action == Power::Action::Hibernate)
            leave([action] { Power::Do(action); });
        else
            leave([&shell, action] { SessionEnd::Start(shell, action); });
    });
}

void ShowSecurityWindow(ShellClient& shell)
{
    // A question or a menu of the taskbar would keep the mouse and the keyboard.
    for (int i = 0; i < 10 && QApplication::activePopupWidget(); ++i)
        QApplication::activePopupWidget()->close();
    for (int i = 0; i < 10 && QApplication::activeModalWidget(); ++i)
        QApplication::activeModalWidget()->close();
    if (LogonView::IsAvailable()) {
        if (!CoverScreen::Current())
            ShowSecurityScreen(shell);
        return;
    }
    if (auto* screen = CoverScreen::Open(CoverScreen::Background::Plain, QStringLiteral("security")))
        screen->Push(new SecurityWindow(shell));
}

}

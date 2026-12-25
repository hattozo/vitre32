// SPDX-License-Identifier: BSD-2-Clause
#include "Power.h"
#include "RootDialog.h"
#include "SwitchUser.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>

namespace Vitre::Power {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Power", text); }

bool HasSystemd() { return QFileInfo(QStringLiteral("/run/systemd/system")).isDir(); }

QStringList CommandFor(Action action, bool hasSystemd)
{
    auto const verb = action == Action::Restart ? QStringLiteral("reboot") : action == Action::StandBy ? QStringLiteral("suspend") : action == Action::Hibernate ? QStringLiteral("hibernate") : QStringLiteral("poweroff");
    // It would ask on the console, which nobody sees.
    if (auto const program = QStandardPaths::findExecutable(QStringLiteral("systemctl")); hasSystemd && !program.isEmpty())
        return { program, QStringLiteral("--no-ask-password"), verb };
    if (auto const program = QStandardPaths::findExecutable(QStringLiteral("loginctl")); !hasSystemd && !program.isEmpty())
        return { program, verb };
    if (action == Action::StandBy || action == Action::Hibernate) {
        // "ZZZ" hibernates.
        auto const program = QStandardPaths::findExecutable(action == Action::StandBy ? QStringLiteral("zzz") : QStringLiteral("ZZZ"));
        return program.isEmpty() ? QStringList {} : QStringList { program };
    }
    // Works for members of the operator group on the BSDs.
    auto const program = QStandardPaths::findExecutable(QStringLiteral("shutdown"));
    if (program.isEmpty())
        return {};
#ifdef __linux__
    auto const off = QStringLiteral("-h");
#else
    auto const off = QStringLiteral("-p");
#endif
    return { program, action == Action::Restart ? QStringLiteral("-r") : off, QStringLiteral("now") };
}

bool CanHibernate()
{
    auto const question = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("CanHibernate"));
    auto const answer = QDBusConnection::systemBus().call(question, QDBus::Block, 1000).arguments().value(0).toString();
    return answer == QLatin1String("yes");
}

void Do(Action action, QWidget* parent, std::function<void()> const& refused)
{
    auto const complain = [action, refused, parent = QPointer<QWidget>(parent)](QString const& why) {
        if (refused)
            refused();
        auto const what = action == Action::Restart ? Tr("The computer could not be restarted.") : action == Action::StandBy ? Tr("The computer could not be put on standby.") : action == Action::Hibernate ? Tr("The computer could not hibernate.") : Tr("The computer could not be shut down.");
        QMessageBox::warning(parent, Tr("Shut Down Windows"), why.isEmpty() ? what : what + QStringLiteral("\n\n") + why);
    };
    auto const command = CommandFor(action);
    if (command.isEmpty()) {
        complain(Tr("No program for that was found."));
        return;
    }
    auto* process = new QProcess(qApp);
    process->setStandardInputFile(QProcess::nullDevice());
    process->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(process, &QProcess::finished, process, [process, complain, refused, action, command, parent = QPointer<QWidget>(parent)](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        // Being ended itself means that the system is going down.
        if (status == QProcess::NormalExit && code == 0)
            return;
        // Only an administrator may do that to others. The login screen has none.
        if (status == QProcess::NormalExit && !qEnvironmentVariableIsSet("VITRE_LOGIN") && SwitchUser::AreOthersLoggedOn()) {
            if (refused)
                refused(); // the question has to be seen
            bool const isEnd = action == Action::ShutDown || action == Action::Restart;
            auto asRoot = command;
            if (HasSystemd())
                asRoot << QStringLiteral("--check-inhibitors=no");
            RootDialog::Run(parent, Tr("Shut Down Windows"), isEnd ? Tr("shut down while others are logged on") : Tr("do that while others are logged on"), asRoot);
            return;
        }
        if (status == QProcess::NormalExit)
            complain(QString::fromLocal8Bit(process->readAll()).trimmed());
    });
    QObject::connect(process, &QProcess::errorOccurred, process, [process, complain](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        complain(process->errorString());
    });
    process->start(command.first(), command.mid(1));
}

}

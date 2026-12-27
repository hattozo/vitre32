// SPDX-License-Identifier: BSD-2-Clause
#include "Priority.h"

#include <LibVitreShell/RootDialog.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>

#include <cerrno>
#include <sys/resource.h>
#include <unistd.h>

namespace Vitre::Priority {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::Priority", text); }

int NiceOf(Class priority)
{
    static constexpr std::array nice { -15, -10, -5, 0, 10, 19 };
    return nice[std::size_t(priority)];
}

Class ClassOf(int nice)
{
    return nice <= -13 ? Class::Realtime : nice <= -8 ? Class::High : nice < 0 ? Class::AboveNormal : nice < 5 ? Class::Normal : nice < 15 ? Class::BelowNormal : Class::Low;
}

QString NameOf(Class priority)
{
    switch (priority) {
    case Class::Realtime:
        return Tr("&Realtime");
    case Class::High:
        return Tr("&High");
    case Class::AboveNormal:
        return Tr("&Above Normal");
    case Class::Normal:
        return Tr("&Normal");
    case Class::BelowNormal:
        return Tr("&Below Normal");
    case Class::Low:
        return Tr("&Low");
    }
    return {};
}

std::optional<Class> Of(pid_t process)
{
    errno = 0;
    int const nice = ::getpriority(PRIO_PROCESS, id_t(process));
    if (nice == -1 && errno != 0)
        return {};
    return ClassOf(nice);
}

// On Linux, each thread has a priority of its own.
static QList<pid_t> ThreadsOf(pid_t process)
{
    QList<pid_t> threads;
    for (auto const& name : QDir(QStringLiteral("/proc/%1/task").arg(process)).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        threads << name.toInt();
    return threads.isEmpty() ? QList<pid_t> { process } : threads;
}

// RealtimeKit gives the user's own programs a higher priority, without a password.
static QDBusMessage AskRealtimeKit(pid_t process, pid_t thread, int nice)
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.RealtimeKit1"), QStringLiteral("/org/freedesktop/RealtimeKit1"), QStringLiteral("org.freedesktop.RealtimeKit1"), QStringLiteral("MakeThreadHighPriorityWithPID"));
    message << qulonglong(process) << qulonglong(thread) << nice;
    return message;
}

bool Set(pid_t process, QString const& program, Class priority, QWidget* parent)
{
    int const nice = NiceOf(priority);
    QStringList left;
    for (pid_t const thread : ThreadsOf(process)) {
        if (::setpriority(PRIO_PROCESS, id_t(thread), nice) == 0 || errno == ESRCH)
            continue;
        if (nice < 0 && left.isEmpty() && QDBusConnection::systemBus().call(AskRealtimeKit(process, thread, nice), QDBus::Block, 1000).type() == QDBusMessage::ReplyMessage)
            continue;
        left << QString::number(thread);
    }
    if (left.isEmpty())
        return true;
    return RootDialog::Run(parent, Tr("Windows Task Manager"), Tr("change the priority of \"%1\"").arg(program), QStringList { QStringLiteral("renice"), QStringLiteral("-n"), QString::number(nice), QStringLiteral("-p") } + left);
}

void RaiseMyself()
{
    int const nice = NiceOf(Class::High);
    if (::setpriority(PRIO_PROCESS, 0, nice) == 0)
        return;
    // Nobody waits for the answer: it may take long when nothing else works, either.
    QDBusConnection::systemBus().send(AskRealtimeKit(::getpid(), ::getpid(), nice));
}

}

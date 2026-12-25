// SPDX-License-Identifier: BSD-2-Clause
// Becomes another program, in a unit of systemd with its name:
//   StartProgram ID COMMAND [ARGUMENTS]...
// The portal takes the name of a program from there, and refuses global shortcuts
// to those without one. If that is not possible, the program starts anyway.
#include <LibVitreShell/Launcher.h>

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QFile>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <unistd.h>

// What StartTransientUnit() takes: (sv) and (sa(sv))
struct SystemdProperty {
    QString name;
    QDBusVariant value;
};
struct SystemdUnit {
    QString name;
    QList<SystemdProperty> properties;
};
static QDBusArgument& operator<<(QDBusArgument& argument, SystemdProperty const& property)
{
    argument.beginStructure();
    argument << property.name << property.value;
    argument.endStructure();
    return argument;
}
static QDBusArgument const& operator>>(QDBusArgument const& argument, SystemdProperty& property)
{
    argument.beginStructure();
    argument >> property.name >> property.value;
    argument.endStructure();
    return argument;
}
static QDBusArgument& operator<<(QDBusArgument& argument, SystemdUnit const& unit)
{
    argument.beginStructure();
    argument << unit.name;
    argument.beginArray(QMetaType::fromType<SystemdProperty>());
    for (auto const& property : unit.properties)
        argument << property;
    argument.endArray();
    argument.endStructure();
    return argument;
}
static QDBusArgument const& operator>>(QDBusArgument const& argument, SystemdUnit& unit)
{
    argument.beginStructure();
    argument >> unit.name;
    argument.beginArray();
    while (!argument.atEnd()) {
        SystemdProperty property;
        argument >> property;
        unit.properties << property;
    }
    argument.endArray();
    argument.endStructure();
    return argument;
}

static void EnterScope(QString const& scope, qint64 process)
{
    qDBusRegisterMetaType<SystemdProperty>();
    qDBusRegisterMetaType<SystemdUnit>();
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
        QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartTransientUnit"));
    message.setAutoStartService(false);
    QDBusArgument properties;
    properties.beginArray(QMetaType::fromType<SystemdProperty>());
    for (auto const& property : { SystemdProperty { QStringLiteral("PIDs"), QDBusVariant(QVariant::fromValue(QList<uint> { uint(process) })) },
             SystemdProperty { QStringLiteral("Slice"), QDBusVariant(QStringLiteral("app.slice")) },
             SystemdProperty { QStringLiteral("CollectMode"), QDBusVariant(QStringLiteral("inactive-or-failed")) } })
        properties << property;
    properties.endArray();
    QDBusArgument others;
    others.beginArray(QMetaType::fromType<SystemdUnit>());
    others.endArray();
    message << scope << QStringLiteral("fail") << QVariant::fromValue(properties) << QVariant::fromValue(others);
    if (QDBusConnection::sessionBus().call(message, QDBus::Block, 1000).type() != QDBusMessage::ReplyMessage)
        return;
    // It answers before this has happened.
    for (int i = 0; i < 200; ++i) {
        QFile file(QStringLiteral("/proc/self/cgroup"));
        if (!file.open(QIODevice::ReadOnly) || file.readAll().contains(scope.toUtf8()))
            return;
        ::usleep(5000);
    }
}

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::cerr << "Usage: StartProgram ID COMMAND [ARGUMENTS]...\n";
        return 2;
    }
    {
        int count = 1; // Qt must not look at the arguments of the other program
        QCoreApplication const app(count, argv);
        EnterScope(Vitre::Launcher::ScopeFor(QString::fromLocal8Bit(argv[1]), ::getpid()), ::getpid());
    }
    ::execvp(argv[2], argv + 2);
    std::cerr << argv[2] << ": " << std::strerror(errno) << '\n';
    return 127;
}

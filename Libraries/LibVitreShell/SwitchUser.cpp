// SPDX-License-Identifier: BSD-2-Clause
#include "SwitchUser.h"

#include <LibVitreCore/LogonMessage.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QFileInfo>
#include <QList>
#include <QVariantMap>

#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace Vitre::SwitchUser {

static constexpr QLatin1String s_service("org.freedesktop.login1");
static constexpr QLatin1String s_path("/org/freedesktop/login1");
static constexpr QLatin1String s_manager("org.freedesktop.login1.Manager");

namespace {

struct Seated {
    QString id;
    uint user { 0 };
    QString login;
    bool isLoginScreen { false };
    bool isDesktop { false };
};

}

static QDBusMessage Ask(QString const& path, QString const& interface, QString const& method, QVariantList const& arguments = {})
{
    auto question = QDBusMessage::createMethodCall(s_service, path, interface, method);
    question.setArguments(arguments);
    return QDBusConnection::systemBus().call(question, QDBus::Block, 2000);
}

static QString Seat() { return qEnvironmentVariable("XDG_SEAT", QStringLiteral("seat0")); }

// Who is at this screen and keyboard
static QList<Seated> Sessions()
{
    QList<Seated> result;
    auto const answer = Ask(s_path, s_manager, QStringLiteral("ListSessions"));
    if (answer.type() != QDBusMessage::ReplyMessage || answer.arguments().isEmpty())
        return result;
    auto const list = answer.arguments().first().value<QDBusArgument>();
    list.beginArray();
    while (!list.atEnd()) {
        Seated session;
        QString seat;
        QDBusObjectPath path;
        list.beginStructure();
        list >> session.id >> session.user >> session.login >> seat >> path;
        list.endStructure();
        if (seat != Seat())
            continue;
        auto const details = Ask(path.path(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"), { QStringLiteral("org.freedesktop.login1.Session") });
        if (details.type() != QDBusMessage::ReplyMessage || details.arguments().isEmpty())
            continue;
        auto const properties = qdbus_cast<QVariantMap>(details.arguments().first());
        // One that has ended, but left programs behind
        if (properties.value(QStringLiteral("State")).toString() == QLatin1String("closing"))
            continue;
        auto const kind = properties.value(QStringLiteral("Class")).toString();
        auto const type = properties.value(QStringLiteral("Type")).toString();
        session.isLoginScreen = kind == QLatin1String("greeter");
        session.isDesktop = kind.startsWith(QLatin1String("user")) && (type == QLatin1String("wayland") || type == QLatin1String("x11"));
        result << session;
    }
    list.endArray();
    return result;
}

static QString LoginScreen()
{
    for (auto const& session : Sessions()) {
        if (session.isLoginScreen)
            return session.id;
    }
    return {};
}

// SDDM and LightDM have one of their own.
static QString OtherManager() { return qEnvironmentVariable("XDG_SEAT_PATH"); }

bool IsAvailable()
{
    if (qEnvironmentVariableIsSet("VITRE_NESTED"))
        return false;
    if (!OtherManager().isEmpty())
        return true;
    if (QFileInfo::exists(QString::fromLatin1(Logon::SwitchSocket)))
        return true;
    return !LoginScreen().isEmpty();
}

void LockAndLeave()
{
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.LockScreen"), QStringLiteral("/Lock"), QStringLiteral("org.vitre32.LockScreen"), QStringLiteral("SwitchUser")));
}

bool ShowLoginScreen()
{
    if (auto const open = LoginScreen(); !open.isEmpty())
        return GoTo(open);
    if (!OtherManager().isEmpty()) {
        auto const question = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DisplayManager"), OtherManager(), QStringLiteral("org.freedesktop.DisplayManager.Seat"), QStringLiteral("SwitchToGreeter"));
        return QDBusConnection::systemBus().call(question, QDBus::Block, 5000).type() == QDBusMessage::ReplyMessage;
    }
    // It says whether we may, and then shows it.
    int const socket = Logon::Connect(Logon::SwitchSocket);
    if (socket < 0)
        return false;
    timeval const patience { 2, 0 };
    ::setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
    auto const answer = Logon::Receive(socket);
    ::close(socket);
    return answer && !answer->empty() && answer->front() == "yes";
}

QString SessionOf(QString const& login)
{
    for (auto const& session : Sessions()) {
        if (session.isDesktop && session.login == login)
            return session.id;
    }
    return {};
}

bool GoTo(QString const& session) { return Ask(s_path, s_manager, QStringLiteral("ActivateSession"), { session }).type() == QDBusMessage::ReplyMessage; }

bool AreOthersLoggedOn()
{
    for (auto const& session : Sessions()) {
        if (!session.isLoginScreen && session.user != ::getuid())
            return true;
    }
    return false;
}

void Watch(QObject* receiver, char const* slot)
{
    for (auto const* signal : { "SessionNew", "SessionRemoved" })
        QDBusConnection::systemBus().connect(s_service, s_path, s_manager, QLatin1String(signal), receiver, slot);
}

}

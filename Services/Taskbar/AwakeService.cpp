// SPDX-License-Identifier: BSD-2-Clause
#include "AwakeService.h"

#include <LibVitreCore/Log.h>
#include <LibVitreWayland/ShellClient.h>

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

#include <utility>

namespace Vitre {

// The same under the older name, at an object of its own
class AwakeInhibit final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PowerManagement.Inhibit")
public:
    explicit AwakeInhibit(AwakeService& service)
        : QObject(&service)
        , m_service(service)
    {
    }

public Q_SLOTS:
    uint Inhibit(QString const& program, QString const&)
    {
        uint const cookie = ++m_service.m_last;
        m_service.m_requests.insert(cookie, { message().service(), program });
        m_service.m_watcher->addWatchedService(message().service());
        m_service.Update();
        return cookie;
    }
    void UnInhibit(uint cookie) { m_service.UnInhibit(cookie); }
    bool HasInhibit() const { return !m_service.m_requests.isEmpty(); }

private:
    AwakeService& m_service;
};

static constexpr auto s_login = QLatin1String("org.freedesktop.login1");
static constexpr auto s_manager = QLatin1String("org.freedesktop.login1.Manager");

AwakeService::AwakeService(ShellClient& shell)
    : m_shell(shell)
    , m_watcher(new QDBusServiceWatcher(this))
{
    auto bus = QDBusConnection::sessionBus();
    m_watcher->setConnection(bus);
    m_watcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](QString const& name) {
        m_watcher->removeWatchedService(name);
        m_requests.removeIf([&](auto const& one) { return one.value().owner == name; });
        Update();
    });
    // Another desktop may have the names, on which this one is a window then.
    for (auto const* path : { "/org/freedesktop/ScreenSaver", "/ScreenSaver" })
        bus.registerObject(QLatin1String(path), this, QDBusConnection::ExportAllSlots);
    auto* older = new AwakeInhibit(*this);
    bus.registerObject(QStringLiteral("/org/freedesktop/PowerManagement/Inhibit"), older, QDBusConnection::ExportAllSlots);
    for (auto const* name : { "org.freedesktop.ScreenSaver", "org.freedesktop.PowerManagement", "org.freedesktop.PowerManagement.Inhibit" })
        bus.registerService(QLatin1String(name));

    if (qEnvironmentVariableIsSet("VITRE_NESTED"))
        return;
    auto const read = [this](QString const& what) {
        m_isAsked = what.split(QLatin1Char(':')).contains(QLatin1String("idle"));
        Update();
    };
    auto const ask = [this, read] {
        auto message = QDBusMessage::createMethodCall(s_login, QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        message << QString(s_manager) << QStringLiteral("BlockInhibited");
        auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, read] {
            watcher->deleteLater();
            if (QDBusPendingReply<QDBusVariant> const reply = *watcher; !reply.isError())
                read(reply.value().variant().toString());
        });
    };
    ask();
    m_ask = ask;
    QDBusConnection::systemBus().connect(s_login, QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this, SLOT(LoginChanged()));
}

uint AwakeService::Inhibit(QString const& program, QString const&)
{
    uint const cookie = ++m_last;
    auto const owner = message().service();
    m_requests.insert(cookie, { owner, program });
    m_watcher->addWatchedService(owner);
    Update();
    return cookie;
}

void AwakeService::UnInhibit(uint cookie)
{
    m_requests.remove(cookie);
    Update();
}

void AwakeService::Lock() { m_shell.Lock(); }
void AwakeService::LoginChanged() { m_ask(); }

void AwakeService::Update()
{
    bool const isWanted = m_isAsked || !m_requests.isEmpty();
    if (isWanted == std::exchange(m_isAwake, isWanted))
        return;
    if (isWanted)
        Log(LogLevel::Info, "Taskbar", "the screens stay on for " + (m_requests.isEmpty() ? std::string("systemd-inhibit") : m_requests.last().program.toStdString()));
    m_shell.KeepAwake(isWanted);
}

}

#include "AwakeService.moc"

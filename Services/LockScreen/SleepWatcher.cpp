// SPDX-License-Identifier: BSD-2-Clause
#include "SleepWatcher.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace Vitre32 {

static constexpr QLatin1String s_service("org.freedesktop.login1");
static constexpr QLatin1String s_path("/org/freedesktop/login1");
static constexpr QLatin1String s_manager("org.freedesktop.login1.Manager");

SleepWatcher::SleepWatcher(QObject* parent)
    : QObject(parent)
{
    auto bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return;
    bus.connect(s_service, s_path, s_manager, QStringLiteral("PrepareForSleep"), this, SLOT(PrepareForSleep(bool)));
    DelaySleep();

    auto message = QDBusMessage::createMethodCall(s_service, s_path, s_manager, QStringLiteral("GetSession"));
    auto const id = qEnvironmentVariable("XDG_SESSION_ID");
    message << (id.isEmpty() ? QStringLiteral("auto") : id);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QDBusObjectPath> const reply = *watcher;
        if (reply.isError())
            return;
        QDBusConnection::systemBus().connect(s_service, reply.value().path(), QStringLiteral("org.freedesktop.login1.Session"),
            QStringLiteral("Lock"), this, SLOT(LockAsked()));
    });
}

void SleepWatcher::DelaySleep()
{
    auto message = QDBusMessage::createMethodCall(s_service, s_path, s_manager, QStringLiteral("Inhibit"));
    message << QStringLiteral("sleep") << QStringLiteral("Vitre32") << QStringLiteral("Locks the screen first") << QStringLiteral("delay");
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QDBusUnixFileDescriptor> const reply = *watcher;
        if (!reply.isError())
            m_delay = reply.value();
    });
}

void SleepWatcher::PrepareForSleep(bool sleeping)
{
    if (sleeping)
        Q_EMIT LockNeeded();
    else
        DelaySleep(); // for the next time
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "Inhibit.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace Vitre {

static constexpr uint s_idle = 8; // the only one of its flags that Vitre32 knows

static QDBusMessage Ask(char const* method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"), QStringLiteral("/org/freedesktop/ScreenSaver"), QStringLiteral("org.freedesktop.ScreenSaver"), QLatin1String(method));
}

void InhibitPortal::Inhibit(QDBusObjectPath const& handle, QString const& appId, QString const&, uint flags, QVariantMap const& options)
{
    auto const path = handle.path();
    if (m_requests.contains(path))
        return;
    auto& request = m_requests[path];
    request.handle = std::make_unique<PortalHandle>(path, false);
    connect(request.handle.get(), &PortalHandle::CloseRequested, this, [this, path] { End(path); }, Qt::QueuedConnection);
    if (!(flags & s_idle))
        return;
    auto message = Ask("Inhibit");
    message << (appId.isEmpty() ? QStringLiteral("portal") : appId) << options.value(QStringLiteral("reason")).toString();
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, path] {
        watcher->deleteLater();
        QDBusPendingReply<uint> const reply = *watcher;
        if (reply.isError())
            return;
        if (auto const it = m_requests.find(path); it != m_requests.end())
            it->second.cookie = reply.value();
        else
            Release(reply.value()); // it has ended meanwhile
    });
}

void InhibitPortal::End(QString const& path)
{
    auto const it = m_requests.find(path);
    if (it == m_requests.end())
        return;
    if (it->second.cookie)
        Release(it->second.cookie);
    m_requests.erase(it);
}

void InhibitPortal::Release(uint cookie)
{
    auto message = Ask("UnInhibit");
    message << cookie;
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

}

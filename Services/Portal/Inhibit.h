// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortalHandle.h"

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QVariantMap>

#include <map>
#include <memory>

namespace Vitre {

// Implements org.freedesktop.impl.portal.Inhibit, by which programs in a sandbox and some
// players ask for the screens to stay on. The taskbar does it (AwakeService).
class InhibitPortal final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Inhibit")
    Q_PROPERTY(uint version READ Version)
public:
    explicit InhibitPortal(QObject& portal)
        : QDBusAbstractAdaptor(&portal)
    {
    }
    uint Version() const { return 3; }

public Q_SLOTS:
    // The names are given by the protocol.
    void Inhibit(QDBusObjectPath const& handle, QString const& appId, QString const& window, uint flags, QVariantMap const& options);
    // Nobody is told of the end of a session here.
    uint CreateMonitor(QDBusObjectPath const&, QDBusObjectPath const&, QString const&, QString const&) { return PortalFailed; }
    void QueryEndResponse(QDBusObjectPath const&) { }

private:
    struct Request {
        std::unique_ptr<PortalHandle> handle;
        uint cookie { 0 };
    };
    void End(QString const& path);
    static void Release(uint cookie);

    std::map<QString, Request> m_requests;
};

}

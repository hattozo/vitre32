// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusConnection>
#include <QObject>

namespace Vitre {

// org.vitre32.LockScreen on the message bus, for the taskbar: "Switch User"
class LockService final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.vitre32.LockScreen")
public:
    LockService()
    {
        auto bus = QDBusConnection::sessionBus();
        bus.registerObject(QStringLiteral("/Lock"), this, QDBusConnection::ExportScriptableSlots);
        bus.registerService(QStringLiteral("org.vitre32.LockScreen"));
    }

public Q_SLOTS:
    // Locks the session and goes to the login screen.
    Q_SCRIPTABLE void SwitchUser() { Q_EMIT SwitchWanted(); }

Q_SIGNALS:
    void SwitchWanted();
};

}

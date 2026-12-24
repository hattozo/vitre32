// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusUnixFileDescriptor>
#include <QObject>

namespace Vitre32 {

// Learns from logind (systemd or elogind) when the computer is about to sleep,
// or when someone ran "loginctl lock-session". Does nothing where there is none.
class SleepWatcher final : public QObject {
    Q_OBJECT
public:
    explicit SleepWatcher(QObject* parent = nullptr);

    // The screen is locked: the computer may sleep now.
    void Ready() { m_delay = {}; }

Q_SIGNALS:
    void LockNeeded();

private Q_SLOTS:
    void PrepareForSleep(bool sleeping);
    void LockAsked() { Q_EMIT LockNeeded(); }

private:
    void DelaySleep();

    QDBusUnixFileDescriptor m_delay; // sleeping waits while this is open
};

}

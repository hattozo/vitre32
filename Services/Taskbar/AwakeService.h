// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusContext>
#include <QMap>
#include <QObject>

#include <functional>

class QDBusServiceWatcher;

namespace Vitre {

class ShellClient;

// Programs ask here for the screens to stay on, as browsers and players do for a video and
// games while they run: org.freedesktop.ScreenSaver, and the older
// org.freedesktop.PowerManagement.Inhibit. Whatever they ask for ends with them.
// It also follows "systemd-inhibit --what=idle".
class AwakeService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")
public:
    explicit AwakeService(ShellClient&);

public Q_SLOTS:
    // The names are given by the interface.
    uint Inhibit(QString const& program, QString const& reason);
    void UnInhibit(uint cookie);
    void SimulateUserActivity() { }
    bool GetActive() const { return false; }
    void Lock();

private Q_SLOTS:
    void LoginChanged();

private:
    friend class AwakeInhibit;
    void Update();

    ShellClient& m_shell;
    QDBusServiceWatcher* m_watcher;
    struct Request {
        QString owner;
        QString program;
    };
    QMap<uint, Request> m_requests;
    uint m_last { 0 };
    bool m_isAsked { false }; // by systemd-inhibit
    bool m_isAwake { false };
    std::function<void()> m_ask;
};

}

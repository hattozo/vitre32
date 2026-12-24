// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "NotificationStack.h"

#include <LibVitre32Shell/Launcher.h>
#include <LibVitre32Wayland/ShellClient.h>

#include <QStringList>
#include <QVariantMap>

namespace Vitre32 {

// Implements the notifications of freedesktop.org, version 1.2.
class NotificationService final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    NotificationService();

public Q_SLOTS:
    // The names are given by the protocol.
    QStringList GetCapabilities() const;
    QString GetServerInformation(QString& vendor, QString& version, QString& specVersion) const;
    uint Notify(QString const& program, uint replaces, QString const& icon, QString const& summary, QString const& body, QStringList const& actions,
        QVariantMap const& hints, int timeout);
    void CloseNotification(uint id);

Q_SIGNALS:
    void NotificationClosed(uint id, uint reason);
    void ActionInvoked(uint id, QString const& action);

private:
    enum Reason : uint { ReasonExpired = 1, ReasonDismissed = 2, ReasonClosed = 3 };
    void Close(uint id, Reason);
    QPixmap FindIcon(QString const& program, QString const& icon, QVariantMap const& hints);
    void ShowWindowOf(QString const& program);

    NotificationStack m_stack;
    ShellClient m_shell;
    Launcher m_launcher;
    uint m_next { 1 };
};

}

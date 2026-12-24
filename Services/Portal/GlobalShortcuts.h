// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortalHandle.h"
#include "ShortcutDialog.h"

#include <LibVitre32Shell/Launcher.h>
#include <LibVitre32Wayland/ShellClient.h>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusObjectPath>

#include <map>
#include <memory>

namespace Vitre32 {

// A shortcut on the message bus: (sa{sv})
struct PortalShortcut {
    QString id;
    QVariantMap properties;
};
QDBusArgument& operator<<(QDBusArgument&, PortalShortcut const&);
QDBusArgument const& operator>>(QDBusArgument const&, PortalShortcut&);

// Implements org.freedesktop.impl.portal.GlobalShortcuts, through which
// programs hear of keys while another one has the focus. What the user allowed
// is kept in ~/.config/Vitre32/Shortcuts.ini, with a section for each program.
class GlobalShortcuts final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.GlobalShortcuts")
    Q_PROPERTY(uint version READ Version)
public:
    explicit GlobalShortcuts(QObject& portal);
    ~GlobalShortcuts() override;

    uint Version() const { return 2; }

public Q_SLOTS:
    // The names are given by the protocol.
    uint CreateSession(QDBusObjectPath const& handle, QDBusObjectPath const& session, QString const& appId, QVariantMap const& options, QVariantMap& results);
    uint BindShortcuts(QDBusObjectPath const& handle, QDBusObjectPath const& session, QList<Vitre32::PortalShortcut> const& shortcuts, QString const& parent,
        QVariantMap const& options, QDBusMessage const& message, QVariantMap& results);
    uint ListShortcuts(QDBusObjectPath const& handle, QDBusObjectPath const& session, QVariantMap& results);
    void ConfigureShortcuts(QDBusObjectPath const& session, QString const& parent, QVariantMap const& options);

Q_SIGNALS:
    void Activated(QDBusObjectPath const& session, QString const& id, qulonglong timestamp, QVariantMap const& options);
    void Deactivated(QDBusObjectPath const& session, QString const& id, qulonglong timestamp, QVariantMap const& options);
    void ShortcutsChanged(QDBusObjectPath const& session, QList<Vitre32::PortalShortcut> const& shortcuts);

private:
    struct Shortcut {
        QString id;
        QString description;
        ShortcutKey key;
        int grab { 0 };
    };
    struct Session {
        std::unique_ptr<PortalHandle> handle;
        QString appId;
        QList<Shortcut> shortcuts;

        // While the user is asked
        QDBusMessage request;
        std::unique_ptr<PortalHandle> requestHandle;
        std::unique_ptr<ShortcutDialog> dialog;
        QList<Shortcut> asked;
    };

    Session* Find(QString const& path);
    void Ask(QString const& path);
    void Answered(QString const& path);
    void Bind(Session&, QList<Shortcut> const&);
    void Reply(Session&, uint response);
    void End(QString const& path);
    static QList<PortalShortcut> Describe(QList<Shortcut> const&);

    ShellClient m_shell;
    Launcher m_launcher;
    std::map<QString, std::unique_ptr<Session>> m_sessions;
    int m_nextGrab { 1 };
};

}

Q_DECLARE_METATYPE(Vitre32::PortalShortcut)

// SPDX-License-Identifier: BSD-2-Clause
#include "PortalHandle.h"

#include <QDBusConnection>
#include <QDBusMessage>

namespace Vitre32 {

// The objects behind PortalHandle. Qt takes the interface's name from the class.
class RequestObject final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
public:
    using QObject::QObject;
public Q_SLOTS:
    void Close() { Q_EMIT static_cast<PortalHandle*>(parent())->CloseRequested(); }
};

class SessionObject final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Session")
    Q_PROPERTY(uint version READ Version)
public:
    using QObject::QObject;
    uint Version() const { return 1; }
public Q_SLOTS:
    void Close() { Q_EMIT static_cast<PortalHandle*>(parent())->CloseRequested(); }
Q_SIGNALS:
    void Closed();
};

PortalHandle::PortalHandle(QString path, bool isSession)
    : m_path(std::move(path))
{
    if (isSession)
        m_session = new SessionObject(this);
    QObject* object = m_session ? static_cast<QObject*>(m_session) : new RequestObject(this);
    QDBusConnection::sessionBus().registerObject(m_path, object,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals | QDBusConnection::ExportAllProperties);
}

PortalHandle::~PortalHandle() { QDBusConnection::sessionBus().unregisterObject(m_path); }

void PortalHandle::AnnounceClosed()
{
    if (!m_session)
        return;
    // Not by emitting it: Qt sends such signals from another thread, which finds
    // nothing any more if this object is deleted right afterwards.
    QDBusConnection::sessionBus().send(QDBusMessage::createSignal(m_path, QStringLiteral("org.freedesktop.impl.portal.Session"), QStringLiteral("Closed")));
}

}

#include "PortalHandle.moc"

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortalHandle.h"

#include <LibVitre32Shell/Launcher.h>
#include <LibVitre32Shell/OpenWithDialog.h>

#include <QDBusAbstractAdaptor>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QVariantMap>

#include <map>
#include <memory>

namespace Vitre32 {

// Implements org.freedesktop.impl.portal.AppChooser: asks which program should
// open a file or an address for another one, such as a browser.
class AppChooser final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.AppChooser")
    Q_PROPERTY(uint version READ Version)
public:
    explicit AppChooser(QObject& portal);
    ~AppChooser() override;

    uint Version() const { return 2; }

public Q_SLOTS:
    // The names are given by the protocol.
    uint ChooseApplication(QDBusObjectPath const& handle, QString const& appId, QString const& parent, QStringList const& choices, QVariantMap const& options,
        QDBusMessage const& message, QVariantMap& results);
    void UpdateChoices(QDBusObjectPath const& handle, QStringList const& choices);

private:
    struct Request {
        QDBusMessage message;
        std::unique_ptr<PortalHandle> handle;
        std::unique_ptr<OpenWithDialog> dialog;
    };
    std::vector<DesktopEntry> Programs(QStringList const& ids);
    void Finish(QString const& path, bool accepted);

    Launcher m_launcher;
    std::map<QString, Request> m_requests;
};

}

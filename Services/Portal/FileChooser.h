// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortalHandle.h"

#include <LibVitreShell/FileDialog.h>

#include <QDBusAbstractAdaptor>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QVariantMap>

#include <functional>
#include <map>
#include <memory>

namespace Vitre {

// Implements org.freedesktop.impl.portal.FileChooser: the file dialogs of
// browsers, Electron, GTK programs and those in a sandbox.
class FileChooser final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
    Q_PROPERTY(uint version READ Version)
public:
    explicit FileChooser(QObject& portal);
    ~FileChooser() override;

    uint Version() const { return 4; }

public Q_SLOTS:
    // The names are given by the protocol.
    uint OpenFile(QDBusObjectPath const& handle, QString const& appId, QString const& parent, QString const& title, QVariantMap const& options,
        QDBusMessage const& message, QVariantMap& results);
    uint SaveFile(QDBusObjectPath const& handle, QString const& appId, QString const& parent, QString const& title, QVariantMap const& options,
        QDBusMessage const& message, QVariantMap& results);
    uint SaveFiles(QDBusObjectPath const& handle, QString const& appId, QString const& parent, QString const& title, QVariantMap const& options,
        QDBusMessage const& message, QVariantMap& results);

private:
    struct Request {
        QDBusMessage message;
        std::unique_ptr<PortalHandle> handle;
        std::unique_ptr<FileDialog> dialog;
        std::map<QString, std::function<QString()>> choices; // what each is set to
        QVariantList filters;                                // as they came
        QStringList names;                                   // of SaveFiles
    };
    uint Start(QString const& path, FileDialog::Mode, QString const& title, QVariantMap const& options, QDBusMessage const&);
    void Finish(QString const& path, bool accepted);

    std::map<QString, Request> m_requests;
};

}

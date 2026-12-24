// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "PortalHandle.h"
#include "SourceDialog.h"
#include "Stream.h"

#include <LibVitre32Shell/Launcher.h>

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QSystemTrayIcon>

#include <map>

namespace Vitre32 {

// Implements org.freedesktop.impl.portal.ScreenCast, through which
// xdg-desktop-portal lets programs share the screen.
class ScreenCast final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.ScreenCast")
    Q_PROPERTY(uint AvailableSourceTypes READ SourceTypes)
    Q_PROPERTY(uint AvailableCursorModes READ CursorModes)
    Q_PROPERTY(uint version READ Version)
public:
    enum SourceType : uint { Monitor = 1, Window = 2 };
    enum CursorMode : uint { Hidden = 1, Embedded = 2 };

    explicit ScreenCast(CaptureDisplay&);
    ~ScreenCast() override;

    uint SourceTypes() const { return Monitor | Window; }
    uint CursorModes() const { return Hidden | Embedded; }
    // Later versions can remember what was chosen.
    uint Version() const { return 3; }

public Q_SLOTS:
    // The names are given by the protocol.
    uint CreateSession(QDBusObjectPath const& handle, QDBusObjectPath const& session, QString const& appId, QVariantMap const& options, QVariantMap& results);
    uint SelectSources(QDBusObjectPath const& handle, QDBusObjectPath const& session, QString const& appId, QVariantMap const& options, QVariantMap& results);
    uint Start(QDBusObjectPath const& handle, QDBusObjectPath const& session, QString const& appId, QString const& parent, QVariantMap const& options, QVariantMap& results);

private:
    struct Session {
        std::unique_ptr<PortalHandle> handle;
        uint types { Monitor };
        bool multiple { false };
        bool withCursor { false };

        // While starting
        QDBusMessage request;
        std::unique_ptr<PortalHandle> requestHandle;
        std::unique_ptr<SourceDialog> dialog;
        std::vector<SourceDialog::Choice> choices;
        std::vector<std::unique_ptr<Stream>> streams;
    };

    Session* Find(QString const& path);
    void Chosen(QString const& path);
    void StreamReady(QString const& path);
    void Answer(Session&, uint response, QVariantMap const& results = {});
    void End(QString const& path);
    void UpdateTray();

    CaptureDisplay& m_display;
    PipeWire m_pipeWire;
    Launcher m_launcher;
    std::map<QString, std::unique_ptr<Session>> m_sessions;
    std::unique_ptr<QSystemTrayIcon> m_tray;
};

}

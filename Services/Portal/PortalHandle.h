// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>

namespace Vitre32 {

class SessionObject;

// The responses of all portals
enum PortalResponse : uint { PortalSuccess = 0, PortalCancelled = 1, PortalFailed = 2 };

// A program's request or session at the portal, which can end it.
class PortalHandle final : public QObject {
    Q_OBJECT
public:
    PortalHandle(QString path, bool isSession);
    ~PortalHandle() override;

    void AnnounceClosed(); // for sessions

Q_SIGNALS:
    void CloseRequested();

private:
    QString m_path;
    SessionObject* m_session { nullptr };
};

}

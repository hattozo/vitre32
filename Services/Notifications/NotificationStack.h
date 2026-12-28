// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "NotificationView.h"

#include <QImage>
#include <QPointer>

namespace Vitre {

// The notifications at the top right of the main screen, over everything. They
// share a translucent surface, which exists only while there are any.
class NotificationStack final : public QObject {
    Q_OBJECT
public:
    NotificationStack();
    ~NotificationStack() override;

    // Replaces the one with the same number, if there is one.
    void Show(Notification const&);
    bool Has(uint id) const { return Find(id) >= 0; }
    void Remove(uint id);
    Notification const* Get(uint id) const;

Q_SIGNALS:
    void Expired(uint id);
    void Dismissed(uint id);
    void Invoked(uint id, QString const& action);

private:
    class Surface;
    int Find(uint id) const;
    void Open();
    void Arrange();
    void TakeAway(class NotificationView*);

    QList<Notification> m_notifications;
    QPointer<Surface> m_surface;
};

}

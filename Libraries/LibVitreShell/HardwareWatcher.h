// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

namespace Vitre {

// Tells when something is plugged in or taken out. Only Linux does so far.
class HardwareWatcher final : public QObject {
    Q_OBJECT
public:
    explicit HardwareWatcher(QObject* parent = nullptr);
    ~HardwareWatcher() override;

    struct Event {
        bool isAdded { false }; // or removed
        QString path;           // below /sys
        bool isUsbDevice { false }; // a whole one, and not a part of it
    };
    // What the kernel says: "add@/devices/...", then "NAME=value" and so on. An
    // empty path for everything that doesn't matter.
    static Event Parse(QByteArray const&);

Q_SIGNALS:
    void Changed(); // anything, once it has settled
    void Plugged(QString const& path); // a device for USB
    void Unplugged(QString const& path);

private:
    void Read();

    int m_socket { -1 };
    QTimer m_settled;
};

}

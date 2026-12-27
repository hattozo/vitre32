// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QPixmap>
#include <QString>
#include <QTimer>
#include <QVariantMap>

namespace Vitre {

// What powers the computer: batteries, or a UPS that the system can see. It asks
// UPower, which also knows UPSs on USB, and otherwise reads the files of Linux or
// apm(8) of the BSDs.
class Battery final : public QObject {
    Q_OBJECT
public:
    struct Status {
        bool isPresent { false };
        bool isUps { false };
        bool isInUse { false };    // there is no other power
        bool isCharging { false };
        bool isWorn { false };     // it holds less than two fifths of what it once did
        int percent { 0 };
        int secondsLeft { -1 };    // while in use, if that is known
        bool operator==(Status const&) const = default;
    };

    explicit Battery(QObject* parent = nullptr);
    Status const& Current() const { return m_status; } // all of them together
    QList<Status> Each() const;

    // Whether the user wants to hear that it is worn out, since Windows 7
    static bool WarnsOfWear();
    static constexpr int Low = 10;     // percent, for its pictures
    static constexpr int Reserve = 7;

    // "1:23 hours (82%) remaining", the words of Windows 2000
    static QString Describe(Status const&);
    // The icon for the tray
    static QString IconFor(Status const&);
    // Since Windows Vista, the picture for how full it is, of 32 pixels
    static QPixmap LargePicture(Status const&);
    // /sys/class/power_supply, or another directory like it
    static Status ReadFiles(QString const& directory, QList<Status>* each = nullptr);
    static Status FromUPower(QVariantMap const& device, bool isInUse);

Q_SIGNALS:
    void Changed();

private Q_SLOTS:
    void Update();

private:
    void Set(Status const&);
    void ReadOthers();
    static Status ReadApm();

    Status m_status;
    QTimer m_timer;
};

}

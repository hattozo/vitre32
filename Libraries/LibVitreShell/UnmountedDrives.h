// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDBusObjectPath>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

#include <optional>

class QWidget;

namespace Vitre {

// Drives that are there, but whose files can't be seen yet, as nothing has mounted them.
// Computer lists them beside the others. udisks knows them, and tells of every change.
class UnmountedDrives final : public QObject {
    Q_OBJECT
public:
    struct Drive {
        QString object; // of udisks
        QString device; // "/dev/sdb1"
        QString name;
        QString fileSystem;
        qint64 size { 0 };
        bool isRemovable { false };
        bool isOptical { false };
        bool isEmpty { false }; // a drive for discs without one
        bool isAudio { false }; // with an audio CD, which has no files
        bool operator==(Drive const&) const = default;
    };
    using Interfaces = QMap<QString, QVariantMap>;
    using Objects = QMap<QDBusObjectPath, Interfaces>;

    explicit UnmountedDrives(QObject* parent = nullptr);

    QList<Drive> const& All() const { return m_all; }
    Drive const* Find(QString const& place) const;
    // How such a drive is called in a list of places
    static QString PlaceOf(Drive const& drive) { return QStringLiteral("unmounted:") + drive.object; }
    static bool IsPlace(QString const& path) { return path.startsWith(QLatin1String("unmounted:")); }

    // Where its files are from then on, or nothing. Tells the user why it failed.
    // With a drive of Windows it offers a repair, and tries again after that.
    static QString Mount(Drive const&, QWidget* parent);
    // The disc that the user puts into an empty drive, whose tray opens for that. It asks
    // for it as each version does.
    static std::optional<Drive> AskForDisc(Drive const&, QWidget* parent);
    // An audio CD, in the program that was chosen for them
    static void PlayDisc(QString const& device, QWidget* parent);
    // Only for discs, and without waiting
    static void OpenTray(QString const& device);
    // Where the files of all discs are, which it mounts for that. It never asks anything.
    static QStringList FindDiscs();
    static QList<Drive> Parse(Objects const&);

Q_SIGNALS:
    // Also after one was mounted, wherever that happened
    void Changed();

private:
    static QString TryToMount(Drive const&, QString& error, bool& isUnwanted);
    static bool Repair(Drive const&, QString const& error, QWidget* parent);
    static QList<Drive> Read();
    void Refresh();
    QList<Drive> m_all;
    QTimer m_soon;
};

}

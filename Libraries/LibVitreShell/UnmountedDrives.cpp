// SPDX-License-Identifier: BSD-2-Clause
#include "UnmountedDrives.h"

#include <LibVitreShell/MissingParts.h>
#include <LibVitreShell/RootDialog.h>

#include <QApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QMessageBox>
#include <QPushButton>

#include <algorithm>

Q_DECLARE_METATYPE(Vitre::UnmountedDrives::Interfaces)
Q_DECLARE_METATYPE(Vitre::UnmountedDrives::Objects)

namespace Vitre {

static auto const s_udisks = QStringLiteral("org.freedesktop.UDisks2");
static auto const s_drive = QStringLiteral("org.freedesktop.UDisks2.Drive");
static auto const s_block = QStringLiteral("org.freedesktop.UDisks2.Block");
static auto const s_files = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
static auto const s_partition = QStringLiteral("org.freedesktop.UDisks2.Partition");

UnmountedDrives::UnmountedDrives(QObject* parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    m_soon.setSingleShot(true);
    m_soon.setInterval(300);
    connect(&m_soon, &QTimer::timeout, this, &UnmountedDrives::Refresh);
    auto bus = QDBusConnection::systemBus();
    for (auto const* signal : { "InterfacesAdded", "InterfacesRemoved" })
        bus.connect(s_udisks, {}, QStringLiteral("org.freedesktop.DBus.ObjectManager"), QLatin1String(signal), &m_soon, SLOT(start()));
    bus.connect(s_udisks, {}, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), &m_soon, SLOT(start()));
    Refresh();
}

UnmountedDrives::Drive const* UnmountedDrives::Find(QString const& place) const
{
    auto const it = std::ranges::find_if(m_all, [&](Drive const& drive) { return PlaceOf(drive) == place; });
    return it == m_all.end() ? nullptr : &*it;
}

QList<UnmountedDrives::Drive> UnmountedDrives::Parse(Objects const& objects)
{
    // Those that Windows hides as well: what the computer starts from, reserved space, and
    // what repairs Windows
    static QStringList const s_hidden { QStringLiteral("c12a7328-f81f-11d2-ba4b-00a0c93ec93b"), QStringLiteral("e3c9e316-0b5c-4db8-817d-f92df00215ae"), QStringLiteral("de94bba4-06d1-4d40-a16a-bfd50179d6ac"), QStringLiteral("0x27"), QStringLiteral("0xef") };
    QList<Drive> found;
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        auto const block = it->value(s_block);
        if (block.isEmpty() || !it->contains(s_files) || block.value(QStringLiteral("HintIgnore")).toBool())
            continue;
        if (!qdbus_cast<QByteArrayList>(it->value(s_files).value(QStringLiteral("MountPoints"))).isEmpty())
            continue;
        if (s_hidden.contains(it->value(s_partition).value(QStringLiteral("Type")).toString().toLower()))
            continue;
        auto const device = QString::fromLocal8Bit(block.value(QStringLiteral("Device")).toByteArray().constData());
        // Files that are shown as disks
        if (device.startsWith(QLatin1String("/dev/loop")))
            continue;
        auto const owner = objects.value(block.value(QStringLiteral("Drive")).value<QDBusObjectPath>()).value(s_drive);
        Drive drive;
        drive.object = it.key().path();
        drive.device = device;
        drive.isOptical = owner.value(QStringLiteral("Optical")).toBool();
        drive.isRemovable = drive.isOptical || owner.value(QStringLiteral("Removable")).toBool() || owner.value(QStringLiteral("ConnectionBus")) == QLatin1String("usb");
        drive.name = block.value(QStringLiteral("IdLabel")).toString();
        if (drive.name.isEmpty())
            drive.name = drive.isRemovable ? tr("Removable Disk (%1)").arg(device) : tr("Local Disk (%1)").arg(device);
        drive.fileSystem = block.value(QStringLiteral("IdType")).toString();
        drive.size = block.value(QStringLiteral("Size")).toLongLong();
        found << drive;
    }
    return found;
}

void UnmountedDrives::Refresh()
{
    auto const message = QDBusMessage::createMethodCall(s_udisks, QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<Objects> const reply = *watcher;
        m_all = reply.isError() ? QList<Drive> {} : Parse(reply.value());
        Q_EMIT Changed();
    });
}

QString UnmountedDrives::TryToMount(Drive const& drive, QString& error, bool& isUnwanted)
{
    auto message = QDBusMessage::createMethodCall(s_udisks, drive.object, s_files, QStringLiteral("Mount"));
    message.setInteractiveAuthorizationAllowed(true); // the agent of polkit asks for a password
    message << QVariantMap {};
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto const reply = QDBusConnection::systemBus().call(message, QDBus::BlockWithGui, 120 * 1000);
    QApplication::restoreOverrideCursor();
    if (reply.type() == QDBusMessage::ReplyMessage)
        return reply.arguments().value(0).toString();
    error = reply.errorMessage();
    // Who closes the window with the password knows why.
    isUnwanted = reply.errorName().contains(QLatin1String("NotAuthorized"));
    return {};
}

QString UnmountedDrives::Mount(Drive const& drive, QWidget* parent)
{
    QString error;
    bool isUnwanted = false;
    auto place = TryToMount(drive, error, isUnwanted);
    if (!place.isEmpty() || isUnwanted)
        return place;
    // Linux refuses drives of Windows that weren't shut down cleanly.
    if (drive.fileSystem == QLatin1String("ntfs")) {
        if (!Repair(drive, error, parent))
            return {};
        place = TryToMount(drive, error, isUnwanted);
        if (!place.isEmpty() || isUnwanted)
            return place;
        QMessageBox::warning(parent, tr("Mount"), tr("\"%1\" still can't be mounted. Its file system may need a full check with chkdsk in Windows.").arg(drive.name) + QStringLiteral("\n\n") + error);
        return {};
    }
    QMessageBox::warning(parent, tr("Mount"), tr("\"%1\" can't be mounted.").arg(drive.name) + QStringLiteral("\n\n") + error);
    return {};
}

bool UnmountedDrives::Repair(Drive const& drive, QString const& error, QWidget* parent)
{
    QMessageBox box(QMessageBox::Warning, tr("Repair Drive"), tr("\"%1\" can't be mounted. Its file system is damaged, or Windows did not shut it down properly.").arg(drive.name), QMessageBox::NoButton, parent);
    box.setInformativeText(tr("ntfsfix can try to repair it. It only fixes common problems and removes the mark that says that the drive is damaged. It is not a full check like chkdsk in Windows, and what was not written completely may be lost.\n\n"
                              "If there are important files on the drive, check it with chkdsk in Windows instead. If Windows itself is on it, start Windows and shut it down completely first.\n\n"
                              "Do you want to repair the drive now?"));
    box.setDetailedText(error);
    auto* repair = box.addButton(tr("&Repair"), QMessageBox::AcceptRole);
    auto* cancel = box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() != repair || !drive.device.startsWith(QLatin1String("/dev/")) || !MissingParts::Require(QStringLiteral("ntfs"), parent))
        return false;
    // -d also removes the mark.
    return RootDialog::Run(parent, tr("Repair Drive"), tr("repair the drive \"%1\"").arg(drive.name), { MissingParts::NtfsFix(), QStringLiteral("-d"), drive.device });
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "HardwareApplet.h"
#include "Look.h"
#include "Balloon.h"

#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>

namespace Vitre {

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

}
Q_DECLARE_METATYPE(Vitre::Interfaces)
Q_DECLARE_METATYPE(Vitre::Objects)

namespace Vitre {

static auto const s_udisks = QStringLiteral("org.freedesktop.UDisks2");
static auto const s_drive = QStringLiteral("org.freedesktop.UDisks2.Drive");
static auto const s_block = QStringLiteral("org.freedesktop.UDisks2.Block");
static auto const s_files = QStringLiteral("org.freedesktop.UDisks2.Filesystem");

HardwareApplet::HardwareApplet(QWidget* parent)
    : QWidget(parent)
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    setFixedSize(TrayCell());
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] { setFixedSize(TrayCell()); });
    hide();
    setToolTip(XdgPaths::Edition() == "2000" ? tr("Unplug or Eject Hardware") : tr("Safely Remove Hardware"));
    m_soon.setSingleShot(true);
    m_soon.setInterval(300);
    connect(&m_soon, &QTimer::timeout, this, &HardwareApplet::Refresh);
    auto bus = QDBusConnection::systemBus();
    auto const manager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
    for (auto const* signal : { "InterfacesAdded", "InterfacesRemoved" })
        bus.connect(s_udisks, {}, manager, QLatin1String(signal), &m_soon, SLOT(start()));
    bus.connect(s_udisks, {}, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), &m_soon, SLOT(start()));
    Refresh();

    // One sound for several devices at once, such as those of a hub
    auto const play = [this](char const* event) {
        auto const now = QDateTime::currentMSecsSinceEpoch();
        if (now - std::exchange(m_lastSound, now) > 600)
            Sound::Play(event);
    };
    connect(&m_watcher, &HardwareWatcher::Plugged, this, [this, play](QString const& path) {
        play("DeviceConnect");
        // The kernel looks for a driver meanwhile, and may have to load one.
        QTimer::singleShot(4000, this, [this, path] { CheckDriver(path); });
    });
    connect(&m_watcher, &HardwareWatcher::Unplugged, this, [play] { play("DeviceDisconnect"); });
}

// Whether nobody wants to have a device that was plugged in
void HardwareApplet::CheckDriver(QString const& path)
{
    QDir const device(QStringLiteral("/sys") + path);
    bool hasParts = false;
    for (auto const& part : device.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile kind(device.filePath(part + QStringLiteral("/bInterfaceClass")));
        if (!kind.open(QIODevice::ReadOnly))
            continue;
        hasParts = true;
        // Programs use these directly: smart cards, updates, and what is special
        if (auto const text = kind.readAll().trimmed(); text == "0b" || text == "fe" || text == "ff" || QFile::exists(device.filePath(part + QStringLiteral("/driver"))))
            return;
    }
    if (!hasParts)
        return; // gone again, or disabled
    QFile product(device.filePath(QStringLiteral("product")));
    auto const name = product.open(QIODevice::ReadOnly) ? QString::fromUtf8(product.readAll()).trimmed() : tr("USB Device");
    Sound::Play("DeviceFail");
    ShowBalloon(*this, QStringLiteral("dialog-warning"), tr("Found New Hardware"), tr("There is no driver for %1, so it might not work properly.").arg(name));
}

void HardwareApplet::Refresh()
{
    auto const message = QDBusMessage::createMethodCall(s_udisks, QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<Objects> const reply = *watcher;
        QList<RemovableDrive> drives;
        auto const objects = reply.isError() ? Objects {} : reply.value();
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            auto const drive = it->value(s_drive);
            bool const isUsb = drive.value(QStringLiteral("ConnectionBus")) == QLatin1String("usb");
            if (drive.isEmpty() || drive.value(QStringLiteral("Optical")).toBool() || (!isUsb && !drive.value(QStringLiteral("Removable")).toBool()) || !drive.value(QStringLiteral("MediaAvailable")).toBool())
                continue;
            RemovableDrive found;
            found.object = it.key().path();
            found.name = (drive.value(QStringLiteral("Vendor")).toString() + QLatin1Char(' ') + drive.value(QStringLiteral("Model")).toString()).simplified();
            if (found.name.isEmpty())
                found.name = tr("USB Mass Storage Device");
            found.canPowerOff = drive.value(QStringLiteral("CanPowerOff")).toBool();
            for (auto other = objects.begin(); other != objects.end(); ++other) {
                auto const block = other->value(s_block);
                if (block.value(QStringLiteral("Drive")).value<QDBusObjectPath>().path() != found.object || !other->contains(s_files))
                    continue;
                auto const label = block.value(QStringLiteral("IdLabel")).toString();
                found.labels << (label.isEmpty() ? QString::fromLocal8Bit(block.value(QStringLiteral("Device")).toByteArray().constData()) : label);
                auto const points = qdbus_cast<QByteArrayList>(other->value(s_files).value(QStringLiteral("MountPoints")));
                if (!points.isEmpty())
                    found.mounted << other.key().path();
            }
            drives << found;
        }
        if (drives == m_drives)
            return;
        m_drives = drives;
        setVisible(!m_drives.isEmpty());
        update();
    });
}

void HardwareApplet::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QIcon::fromTheme(QStringLiteral("remove-hardware"), QIcon::fromTheme(QStringLiteral("media-eject"), QIcon::fromTheme(QStringLiteral("drive-removable-media")))).paint(&painter, PaintTrayCell(painter, *this, IsPressed(*this)));
}

// Both buttons show the same, as nothing else is of use here.
void HardwareApplet::mouseReleaseEvent(QMouseEvent* event)
{
    if (rect().contains(event->position().toPoint()))
        ShowMenu();
}

void HardwareApplet::ShowMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    bool const isOld = XdgPaths::Edition() == "2000";
    for (auto const& drive : std::as_const(m_drives)) {
        auto text = (isOld ? tr("Stop %1") : tr("Safely remove %1")).arg(drive.name);
        if (!drive.labels.isEmpty())
            text += QStringLiteral(" - ") + drive.labels.join(QStringLiteral(", "));
        menu->addAction(text.replace(QLatin1Char('&'), QLatin1String("&&")), this, [this, drive] { Remove(drive); });
    }
    menu->popup(BesideTaskbar(*this, mapToGlobal(QPoint(width(), height())), menu->sizeHint(), true));
}

void HardwareApplet::Remove(RemovableDrive const& drive) { Next(drive); }

// First everything on it, one after another, and then the drive itself
void HardwareApplet::Next(RemovableDrive drive)
{
    bool const isLast = drive.mounted.isEmpty();
    auto message = isLast ? QDBusMessage::createMethodCall(s_udisks, drive.object, s_drive, drive.canPowerOff ? QStringLiteral("PowerOff") : QStringLiteral("Eject"))
                          : QDBusMessage::createMethodCall(s_udisks, drive.mounted.first(), s_files, QStringLiteral("Unmount"));
    message << QVariantMap { { QStringLiteral("auth.no_user_interaction"), true } };
    // Writing what is left may take minutes.
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 10 * 60 * 1000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, drive, isLast]() mutable {
        watcher->deleteLater();
        // Not every drive can be turned off, which does no harm.
        if (watcher->isError() && !isLast) {
            Failed(drive);
            return;
        }
        if (!isLast) {
            drive.mounted.removeFirst();
            Next(drive);
            return;
        }
        ShowBalloon(*this, QStringLiteral("dialog-information"), tr("Safe To Remove Hardware"), tr("The '%1' device can now be safely removed from the system.").arg(drive.name));
        Refresh();
    });
}

void HardwareApplet::Failed(RemovableDrive const& drive)
{
    Refresh();
    auto* box = new QMessageBox(QMessageBox::Warning, tr("Problem Ejecting '%1'").arg(drive.name), tr("The device '%1' cannot be stopped right now, as a program is still using it. Close its windows, and try stopping the device again later.").arg(drive.name));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->show();
}

}

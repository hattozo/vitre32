// SPDX-License-Identifier: BSD-2-Clause
#include "HardwareApplet.h"
#include "Look.h"
#include "Applets.h"
#include "AutoPlayWindow.h"
#include "Balloon.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Sound.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/AutoPlay.h>
#include <LibVitreShell/DrawingTablets.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/UnmountedDrives.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <memory>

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
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, [this] { FitTrayCell(*this); });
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
    connect(&m_watcher, &HardwareWatcher::Changed, this, &HardwareApplet::CheckPen);
    QTimer::singleShot(8000, this, &HardwareApplet::CheckPen);
    connect(&m_watcher, &HardwareWatcher::Unplugged, this, [play] { play("DeviceDisconnect"); });
}

// By default, OpenTabletDriver makes a mouse of the pen. Programs for drawing then seem to
// ignore its pressure, and nothing else says why. Only told once.
void HardwareApplet::CheckPen()
{
    if (!IsPenOnlyMouse())
        return;
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    if (settings.GetBool("Tablet", "ToldOfArtistMode").value_or(false))
        return;
    settings.Set("Tablet", "ToldOfArtistMode", "true");
    settings.Save(XdgPaths::SettingsFile());
    ShowBalloon(*this, QStringLiteral("dialog-information"), tr("Your pen works as a mouse"), tr("To draw with pressure, open OpenTabletDriver and choose \"Artist Mode\" as the output mode."));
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
        // What was put in since the last time
        QStringList media;
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            auto const drive = it->value(s_drive);
            bool const isOptical = drive.value(QStringLiteral("Optical")).toBool();
            if (drive.isEmpty() || !drive.value(QStringLiteral("MediaAvailable")).toBool() || !(isOptical || drive.value(QStringLiteral("ConnectionBus")) == QLatin1String("usb") || drive.value(QStringLiteral("Removable")).toBool()))
                continue;
            media << it.key().path();
            if (!m_media || m_media->contains(it.key().path()))
                continue;
            Medium medium { it.key().path(), {}, (drive.value(QStringLiteral("Vendor")).toString() + QLatin1Char(' ') + drive.value(QStringLiteral("Model")).toString()).simplified(), isOptical ? QStringLiteral("Disc") : QStringLiteral("Drive"), {} };
            if (isOptical && drive.value(QStringLiteral("OpticalBlank")).toBool())
                medium.key = QStringLiteral("BlankDisc");
            else if (isOptical && drive.value(QStringLiteral("OpticalNumAudioTracks")).toUInt() > 0 && drive.value(QStringLiteral("OpticalNumDataTracks")).toUInt() == 0)
                medium.key = QStringLiteral("AudioDisc");
            for (auto other = objects.begin(); other != objects.end(); ++other) {
                auto const block = other->value(s_block);
                if (isOptical && block.value(QStringLiteral("Drive")).value<QDBusObjectPath>().path() == medium.drive) {
                    medium.device = QString::fromLocal8Bit(block.value(QStringLiteral("Device")).toByteArray().constData());
                    if (medium.key == QLatin1String("AudioDisc"))
                        medium.name = tr("Audio CD (%1)").arg(medium.device);
                }
                if (block.value(QStringLiteral("Drive")).value<QDBusObjectPath>().path() != medium.drive || !other->contains(s_files) || block.value(QStringLiteral("HintIgnore")).toBool() || block.value(QStringLiteral("HintSystem")).toBool())
                    continue;
                medium.block = other.key().path();
                if (auto const label = block.value(QStringLiteral("IdLabel")).toString(); !label.isEmpty())
                    medium.name = label;
                // Films are on discs with this file system, as a rule.
                if (isOptical && block.value(QStringLiteral("IdType")) == QLatin1String("udf") && drive.value(QStringLiteral("Media")).toString().contains(QLatin1String("dvd")))
                    medium.key = QStringLiteral("VideoDisc");
                if (auto const points = qdbus_cast<QByteArrayList>(other->value(s_files).value(QStringLiteral("MountPoints"))); !points.isEmpty())
                    medium.mounted = QFile::decodeName(points.first().constData());
                break;
            }
            // The kernel needs a moment for the parts of a drive, which come one after another.
            if (medium.block.isEmpty() && medium.key == QLatin1String("Drive")) {
                media.removeLast();
                continue;
            }
            // What is on a disc is only known a moment later.
            if (isOptical && medium.block.isEmpty() && medium.key == QLatin1String("Disc")) {
                auto const now = QDateTime::currentMSecsSinceEpoch();
                if (!m_waiting.contains(medium.drive)) {
                    m_waiting.insert(medium.drive, now);
                    QTimer::singleShot(4000, this, &HardwareApplet::Refresh);
                }
                if (now - m_waiting.value(medium.drive) < 3500) {
                    media.removeLast();
                    continue;
                }
            }
            m_waiting.remove(medium.drive);
            AutoPlayFor(medium);
        }
        m_media = media;
        m_waiting.removeIf([&](auto const& one) { return !objects.value(QDBusObjectPath(one.key())).value(s_drive).value(QStringLiteral("MediaAvailable")).toBool(); });
        if (drives == m_drives)
            return;
        m_drives = drives;
        setVisible(!m_drives.isEmpty());
        update();
    });
}

// Mounts it first if need be
void HardwareApplet::OpenFiles(Medium const& medium)
{
    auto const show = [](QString const& path) { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), path }); };
    if (!medium.mounted.isEmpty()) {
        show(medium.mounted);
        return;
    }
    if (medium.block.isEmpty()) {
        show(QStringLiteral("computer:/"));
        return;
    }
    auto message = QDBusMessage::createMethodCall(s_udisks, medium.block, s_files, QStringLiteral("Mount"));
    message << QVariantMap {};
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 60 * 1000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, show] {
        watcher->deleteLater();
        QDBusPendingReply<QString> const reply = *watcher;
        // Computer has more to say about a drive that can't be mounted.
        show(reply.isError() ? QStringLiteral("computer:/") : reply.value());
    });
}

void HardwareApplet::AutoPlayFor(Medium const& medium)
{
    // The desktop around a nested session does the same.
    if (qEnvironmentVariableIsSet("VITRE_NESTED") && !qEnvironmentVariableIsSet("VITRE_TEST_AUTOPLAY"))
        return;
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    using Action = AutoPlay::Action;
    QString const type = medium.key == QLatin1String("AudioDisc") ? QStringLiteral("x-content/audio-cdda") : medium.key == QLatin1String("VideoDisc") ? QStringLiteral("x-content/video-dvd") : QString();
    auto launcher = std::make_shared<Launcher>();
    auto const* player = type.isEmpty() ? nullptr : launcher->DefaultForType(type);
    auto const play = [this, medium, launcher, id = player ? QString::fromStdString(player->id) : QString()] {
        if (medium.key == QLatin1String("AudioDisc") && !medium.device.isEmpty()) {
            UnmountedDrives::PlayDisc(medium.device, this);
            return;
        }
        if (auto const* program = launcher->Find(id))
            launcher->Launch(*program);
    };
    auto const open = [this, medium] { OpenFiles(medium); };
    switch (AutoPlay::For(settings, medium.key)) {
    case Action::Nothing:
    case Action::Default:
        return;
    case Action::Open:
        open();
        return;
    case Action::Play:
        if (player) {
            play();
            return;
        }
        break;
    case Action::Ask:
        break;
    }
    QList<AutoPlayWindow::Choice> choices;
    if (player)
        choices << AutoPlayWindow::Choice { Launcher::IconFor(player), tr("Play"), tr("using %1").arg(QString::fromStdString(player->name)), play, int(Action::Play), medium.key == QLatin1String("AudioDisc") ? tr("Audio CD options") : medium.key == QLatin1String("VideoDisc") ? tr("DVD movie options") : tr("Media options") };
    if (medium.key != QLatin1String("AudioDisc"))
        choices << AutoPlayWindow::Choice { QIcon::fromTheme(QStringLiteral("system-file-manager"), QIcon::fromTheme(QStringLiteral("folder-open"))), tr("Open folder to view files"), tr("using Windows Explorer"), open, int(Action::Open), tr("General options") };
    // Without a program that plays it, there still is something to choose.
    if (choices.isEmpty())
        choices << AutoPlayWindow::Choice { QIcon::fromTheme(QStringLiteral("multimedia-player")), tr("Play"), tr("using %1").arg(tr("Windows Media Player")), play, int(Action::Play), tr("Audio CD options") };
    choices << AutoPlayWindow::Choice { QIcon::fromTheme(QStringLiteral("process-stop"), QIcon::fromTheme(QStringLiteral("window-close"))), tr("Take no action"), {}, {}, int(Action::Nothing) };
    auto const kinds = AutoPlay::Kinds();
    auto const kind = std::ranges::find_if(kinds, [&](auto const& each) { return medium.key == QLatin1String(each.key); });
    (new AutoPlayWindow(QIcon::fromTheme(kind != kinds.end() ? QLatin1String(kind->icon) : QLatin1String("drive-removable-media"), QIcon::fromTheme(QStringLiteral("drive-removable-media"))), medium.name.isEmpty() ? tr("Removable Disk") : medium.name, medium.key, medium.key == QLatin1String("Drive") ? tr("removable drives") : kind != kinds.end() ? AutoPlay::NameOf(*kind) : QString(), choices))->show();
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

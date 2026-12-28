// SPDX-License-Identifier: BSD-2-Clause
#include "Places.h"

#include "Libraries.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>

namespace Vitre {

static QString Documents() { return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation); }
static QString Desktop() { return QStandardPaths::writableLocation(QStandardPaths::DesktopLocation); }
static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::FolderTree", text); }

QList<MountedVolume> Volumes()
{
    QList<MountedVolume> volumes;
    for (auto const& storage : QStorageInfo::mountedVolumes()) {
        auto const path = storage.rootPath();
        auto const device = QString::fromUtf8(storage.device());
        auto const type = QString::fromUtf8(storage.fileSystemType());
        static QStringList const network { QStringLiteral("nfs"), QStringLiteral("nfs4"), QStringLiteral("cifs"), QStringLiteral("smb3"), QStringLiteral("smbfs"), QStringLiteral("fuse.sshfs") };
        bool const isNetwork = network.contains(type);
        // Not what the system mounts for itself. The first one is always there,
        // also in containers and live systems, where it is on no disk.
        bool const isDisk = path == QLatin1String("/") || device.startsWith(QLatin1String("/dev/")) || type == QLatin1String("zfs") || isNetwork;
        if (!storage.isValid() || !storage.isReady() || !isDisk || path.startsWith(QLatin1String("/boot")) || path.startsWith(QLatin1String("/efi")) || path.startsWith(QLatin1String("/var/lib")) || path.startsWith(QLatin1String("/snap")))
            continue;
        // A disk that is mounted in several places, such as btrfs subvolumes.
        if (path != QLatin1String("/") && path != QLatin1String("/home") && !isNetwork
            && std::any_of(volumes.cbegin(), volumes.cend(), [&](auto const& other) { return other.type.endsWith(device); }))
            continue;
        bool const isOptical = type == QLatin1String("iso9660") || type == QLatin1String("udf");
        auto const label = storage.name();
        MountedVolume volume;
        volume.path = path;
        auto const base = !label.isEmpty() ? label : isOptical ? Tr("Compact Disc") : isNetwork ? Tr("Network Drive") : Tr("Local Disk");
        volume.name = QStringLiteral("%1 (%2)").arg(base, path);
        volume.icon = isOptical ? QIcon::fromTheme(QStringLiteral("drive-optical")) : isNetwork ? QIcon::fromTheme(QStringLiteral("network-drive")) : IconOfDisk(path);
        volume.total = storage.bytesTotal();
        volume.free = storage.bytesAvailable();
        volume.type = device;
        volumes << volume;
    }
    for (auto& volume : volumes)
        volume.type = Tr("Local Disk");
    std::sort(volumes.begin(), volumes.end(), [](auto const& a, auto const& b) { return a.path < b.path; });
    if (auto const path = WineDrive(); !path.isEmpty()) {
        QStorageInfo const storage(path);
        volumes.append({ path, Tr("Wine (C:)"), QIcon::fromTheme(QStringLiteral("drive-harddisk")), storage.bytesTotal(), storage.bytesAvailable(), Tr("Programs for Windows") });
    }
    return volumes;
}

QIcon IconOfDisk(QString const& path)
{
    auto const usual = QIcon::fromTheme(QStringLiteral("drive-harddisk"));
    return path == QLatin1String("/") && XdgPaths::IsSince("Vista") ? QIcon::fromTheme(QStringLiteral("drive-harddisk-system"), usual) : usual;
}

QString WineDrive()
{
    auto const prefix = qEnvironmentVariable("WINEPREFIX", QDir::homePath() + QStringLiteral("/.wine"));
    QFileInfo const drive(prefix + QStringLiteral("/drive_c"));
    return drive.isDir() ? drive.absoluteFilePath() : QString();
}

QString NameOfPlace(QString const& path)
{
    // Windows Vista calls nothing "My" anymore.
    static bool const isVista = XdgPaths::IsSince("Vista");
    if (path == ComputerPlace)
        return isVista ? Tr("Computer") : Tr("My Computer");
    if (path == ControlPlace)
        return Tr("Control Panel");
    if (path == LibrariesPlace)
        return Tr("Libraries");
    if (path.startsWith(ControlPlace)) {
        auto const library = Library::FindPage(path.mid(ControlPlace.size()));
        return library ? library->name : Tr("Control Panel");
    }
    if (path == TrashPlace)
        return Tr("Recycle Bin");
    if (path == Desktop() && path != QDir::homePath())
        return Tr("Desktop");
    if (path == Documents() && path != QDir::homePath())
        return isVista ? Tr("Documents") : Tr("My Documents");
    if (path == QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) && path != QDir::homePath())
        return isVista ? Tr("Pictures") : Tr("My Pictures");
    if (isVista && path != QDir::homePath() && path == QStandardPaths::writableLocation(QStandardPaths::MoviesLocation))
        return Tr("Videos");
    for (auto const& volume : Volumes()) {
        if (volume.path == path)
            return volume.name;
    }
    auto const name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
}

QIcon IconOfPlace(QString const& path)
{
    if (path == LibrariesPlace)
        return QIcon::fromTheme(QStringLiteral("vitre32-libraries"), QIcon::fromTheme(QStringLiteral("folder-documents")));
    if (path.startsWith(ControlPlace + QStringLiteral("Library-"))) {
        if (auto const library = Library::FindPage(path.mid(ControlPlace.size())))
            return library->Icon();
    }
    if (path == QLatin1String("/"))
        return IconOfDisk(path);
    auto const name = path == ComputerPlace ? QStringLiteral("my-computer")
        : path.startsWith(ControlPlace) ? QStringLiteral("control-panel")
        : path == TrashPlace ? QStringLiteral("user-trash")
        : path == Desktop()  ? QStringLiteral("user-desktop")
        : path == Documents() ? QStringLiteral("my-documents")
        : path == QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) ? QStringLiteral("folder-pictures")
        : path == QStandardPaths::writableLocation(QStandardPaths::MusicLocation) && XdgPaths::IsSince("Vista")    ? QStringLiteral("folder-music")
        : path == QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) && XdgPaths::IsSince("Vista") ? QStringLiteral("folder-download")
        : path == QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) && path != QDir::homePath() && XdgPaths::IsSince("Vista") ? QStringLiteral("folder-videos")
        : path == QDir::homePath() && XdgPaths::IsSince("Vista")                                                    ? QStringLiteral("user-home")
        : !path.isEmpty() && path == WineDrive() ? QStringLiteral("drive-harddisk")
                                                                                     : QStringLiteral("folder");
    return QIcon::fromTheme(name);
}

QIcon IconOfLibrary(QString const& path)
{
    for (auto const& [place, name] : { std::pair { QStandardPaths::DocumentsLocation, "documents" }, { QStandardPaths::MusicLocation, "music" }, { QStandardPaths::PicturesLocation, "pictures" }, { QStandardPaths::MoviesLocation, "videos" } }) {
        if (path == QStandardPaths::writableLocation(place))
            return QIcon::fromTheme(QStringLiteral("vitre32-library-") + QLatin1String(name), IconOfPlace(path));
    }
    return IconOfPlace(path);
}

// What programs opened lately, which GTK, Qt and many others note down.
QStringList RecentFiles(int most, QList<qint64>* times)
{
    QFile file(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel"));
    // One that is this large is not worth the wait.
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return {};
    std::vector<std::pair<QDateTime, QString>> found;
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("bookmark"))
            continue;
        QUrl const url(xml.attributes().value(QLatin1String("href")).toString());
        if (url.isLocalFile())
            found.emplace_back(QDateTime::fromString(xml.attributes().value(QLatin1String("modified")).toString(), Qt::ISODate), url.toLocalFile());
    }
    std::sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
    QStringList files;
    for (auto const& [time, path] : found) {
        if (files.size() == most)
            break;
        // On a network drive that is gone, this could take long.
        if (QFileInfo const info(path); info.isFile() && !files.contains(path)) {
            files << path;
            if (times)
                *times << time.toSecsSinceEpoch();
        }
    }
    return files;
}

}

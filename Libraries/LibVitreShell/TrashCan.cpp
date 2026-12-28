// SPDX-License-Identifier: BSD-2-Clause
#include "TrashCan.h"

#include "RootFiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#include <unistd.h>

namespace Vitre::TrashCan {

static constexpr auto s_everything = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
static QString Translate(char const* text) { return QCoreApplication::translate("TrashCan", text); }

QString HomeDirectory() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash"); }

QStringList Directories()
{
    QStringList directories { HomeDirectory() };
    auto const user = QString::number(::getuid());
    for (auto const& volume : QStorageInfo::mountedVolumes()) {
        if (!volume.isReady() || volume.isReadOnly() || volume.bytesTotal() <= 0)
            continue;
        auto const root = volume.rootPath() == QLatin1String("/") ? QString() : volume.rootPath();
        for (auto const& path : { root + QStringLiteral("/.Trash/") + user, root + QStringLiteral("/.Trash-") + user }) {
            // Someone else could have put a link there, for this to delete other files.
            QFileInfo const info(path);
            if (info.isDir() && !info.isSymLink() && info.ownerId() == ::getuid() && !directories.contains(path))
                directories << path;
        }
    }
    return directories;
}

static QString InfoPath(QString const& path)
{
    QFileInfo const file(path);
    return QDir::cleanPath(file.path() + QStringLiteral("/../info/")) + QLatin1Char('/') + file.fileName() + QStringLiteral(".trashinfo");
}

// The directory that relative paths begin at: that of the disk.
static QString Top(QString const& trash)
{
    QDir directory(trash);
    directory.cdUp();
    if (directory.dirName() == QLatin1String(".Trash"))
        directory.cdUp();
    return directory.path();
}

QList<Item> Items()
{
    QList<Item> items;
    for (auto const& trash : Directories()) {
        for (auto const& file : QDir(trash + QStringLiteral("/files")).entryInfoList(s_everything)) {
            Item item { file.absoluteFilePath(), {}, {} };
            if (QFile info(InfoPath(item.path)); info.open(QIODevice::ReadOnly)) {
                for (auto const& line : info.read(65536).split('\n')) {
                    if (line.startsWith("Path=") && item.original.isEmpty())
                        item.original = QDir::cleanPath(QDir(Top(trash)).absoluteFilePath(QUrl::fromPercentEncoding(line.mid(5).trimmed())));
                    else if (line.startsWith("DeletionDate="))
                        item.deleted = QDateTime::fromString(QString::fromLatin1(line.mid(13).trimmed()), Qt::ISODate);
                }
            }
            items << item;
        }
    }
    return items;
}

int Count()
{
    int count = 0;
    for (auto const& trash : Directories())
        count += int(QDir(trash + QStringLiteral("/files")).entryList(s_everything).size());
    return count;
}

QString Restore(Item const& item, RootFiles* root)
{
    auto const name = QFileInfo(item.original.isEmpty() ? item.path : item.original).fileName();
    if (item.original.isEmpty())
        return Translate("Nobody knows where \"%1\" was.").arg(name);
    QFileInfo const target(item.original);
    if (target.exists() || target.isSymLink())
        return Translate("There is another \"%1\" in \"%2\" now.").arg(name, target.path());
    // The directory that has to be made, or changed
    auto place = target.path();
    while (!QFileInfo(place).isDir() && place.size() > 1)
        place = QFileInfo(place).path();
    if (root && (RootFiles::IsNeededIn(place) || RootFiles::IsNeededFor(item.path))) {
        auto const error = root->Move(item.path, item.original);
        if (error.isEmpty())
            QFile::remove(InfoPath(item.path));
        return error;
    }
    // Does not overwrite what appears there in the meantime.
    if (!QDir().mkpath(target.path()) || !QFile::rename(item.path, item.original))
        return Translate("\"%1\" could not be put back into \"%2\".").arg(name, target.path());
    QFile::remove(InfoPath(item.path));
    return {};
}

QString Delete(Item const& item, RootFiles* root)
{
    if (root && RootFiles::IsNeededFor(item.path)) {
        auto const error = root->Delete({ item.path });
        if (error.isEmpty())
            QFile::remove(InfoPath(item.path));
        return error;
    }
    QFileInfo const file(item.path);
    // Links are deleted, not followed.
    bool const gone = file.isDir() && !file.isSymLink() ? QDir(item.path).removeRecursively() : QFile::remove(item.path);
    if (!gone && (QFileInfo::exists(item.path) || QFileInfo(item.path).isSymLink()))
        return Translate("\"%1\" could not be deleted.").arg(QFileInfo(item.original.isEmpty() ? item.path : item.original).fileName());
    QFile::remove(InfoPath(item.path));
    return {};
}

}

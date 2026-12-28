// SPDX-License-Identifier: BSD-2-Clause
#include "FolderService.h"

#include <LibVitreShell/Launcher.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QUrl>

namespace Vitre {

// Anybody can ask, so nobody shall fill the screen with windows.
static constexpr int s_most = 10;

static QString Explorer() { return QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"); }

FolderService::FolderService()
{
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(QStringLiteral("/org/freedesktop/FileManager1"), this, QDBusConnection::ExportAllSlots);
    // If a program has the name already, it comes here with the end of that.
    if (auto* interface = bus.interface())
        interface->registerService(QStringLiteral("org.freedesktop.FileManager1"), QDBusConnectionInterface::QueueService);
}

QStringList FolderService::FilesIn(QStringList const& addresses)
{
    QStringList files;
    for (auto const& address : addresses) {
        QUrl const url(address);
        auto const path = url.isLocalFile() ? url.toLocalFile() : address;
        // Never what the program could take for an option
        if (path.startsWith(QLatin1Char('/')) && QFileInfo::exists(path))
            files << QDir::cleanPath(path);
    }
    return files;
}

// The program for folders, unless that is Explorer
static std::optional<DesktopEntry> Other()
{
    Launcher launcher;
    auto const* entry = launcher.DefaultForType(QStringLiteral("inode/directory"));
    if (!entry || entry->id.starts_with("org.vitre32."))
        return {};
    return *entry;
}

void FolderService::ShowFolders(QStringList const& addresses, QString const&)
{
    auto const other = Other();
    for (auto const& folder : FilesIn(addresses).mid(0, s_most)) {
        if (other)
            Launcher().Launch(*other, { folder });
        else
            Launcher::Run({ Explorer(), folder }, {}, QStringLiteral("org.vitre32.FileManager"));
    }
}

void FolderService::ShowItems(QStringList const& addresses, QString const&)
{
    // One window for each folder
    QMap<QString, QStringList> folders;
    for (auto const& file : FilesIn(addresses))
        folders[QFileInfo(file).path()] << file;
    auto const other = Other();
    int shown = 0;
    for (auto const& [folder, files] : folders.asKeyValueRange()) {
        if (++shown > s_most)
            return;
        if (!other)
            Launcher::Run(QStringList { Explorer(), QStringLiteral("--select") } + files, {}, QStringLiteral("org.vitre32.FileManager"));
        else if (other->id.starts_with("org.kde.dolphin"))
            Launcher::Run(QStringList { QStringLiteral("dolphin"), QStringLiteral("--select") } + files);
        else if (other->id.starts_with("org.gnome.Nautilus"))
            Launcher::Run(QStringList { QStringLiteral("nautilus"), QStringLiteral("--select") } + files);
        else
            Launcher().Launch(*other, { folder });
    }
}

void FolderService::ShowItemProperties(QStringList const& addresses, QString const&)
{
    for (auto const& file : FilesIn(addresses).mid(0, s_most))
        Launcher::Run({ Explorer(), QStringLiteral("--properties"), file }, {}, QStringLiteral("org.vitre32.FileManager"));
}

}

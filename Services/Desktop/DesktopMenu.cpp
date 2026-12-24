// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopMenu.h"

#include "DesktopModel.h"

#include <QCoreApplication>
#include <QDir>
#include <QMenu>
#include <QMessageBox>

namespace Vitre32 {

static QString Translate(char const* text) { return QCoreApplication::translate("Desktop", text); }

static QString Create(QString const& name, bool directory)
{
    QDir const desktop(DesktopModel::Directory());
    auto unique = name;
    for (int i = 2; QFileInfo(desktop.filePath(unique)).exists() || QFileInfo(desktop.filePath(unique)).isSymLink(); ++i)
        unique = QStringLiteral("%1 %2").arg(name).arg(i);
    QFile file(desktop.filePath(unique));
    if (directory ? desktop.mkdir(unique) : file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return unique;
    QMessageBox::warning(nullptr, Translate("Desktop"), Translate("\"%1\" could not be created.").arg(unique));
    return {};
}

void FillDesktopMenu(QMenu& menu, Launcher& launcher, std::function<void(QString const&)> created)
{
    auto const create = [created = std::move(created)](QString const& name, bool directory) {
        if (auto const unique = Create(name, directory); !unique.isEmpty() && created)
            created(unique);
    };
    menu.addAction(QIcon::fromTheme(QStringLiteral("folder-new")), Translate("New &Folder"), [create] { create(Translate("New Folder"), true); });
    menu.addAction(QIcon::fromTheme(QStringLiteral("document-new")), Translate("New &Text File"), [create] { create(Translate("New File.txt"), false); });
    menu.addSeparator();
    menu.addAction(QIcon::fromTheme(QStringLiteral("system-file-manager")), Translate("Show in File &Manager"),
        [&launcher] { launcher.OpenFile(QFileInfo(DesktopModel::Directory())); });
    menu.addAction(QIcon::fromTheme(QStringLiteral("utilities-terminal")), Translate("Open T&erminal Here"),
        [&launcher] { launcher.OpenTerminal(DesktopModel::Directory()); });
    menu.addSeparator();
    menu.addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-display")), Translate("&Display Settings"),
        [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DisplaySettings") }); });
}

}

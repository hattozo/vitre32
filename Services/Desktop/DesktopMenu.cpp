// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopMenu.h"

#include "DesktopModel.h"
#include "Wallpaper.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/MakeShortcuts.h>

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QUrl>

namespace Vitre {

static QString Translate(char const* text) { return QCoreApplication::translate("Desktop", text); }

static QString UniqueName(QString const& name)
{
    QDir const desktop(DesktopModel::Directory());
    auto unique = name;
    for (int i = 2; QFileInfo(desktop.filePath(unique)).exists() || QFileInfo(desktop.filePath(unique)).isSymLink(); ++i)
        unique = QStringLiteral("%1 %2").arg(name).arg(i);
    return unique;
}

static QString Create(QString const& name, bool directory)
{
    QDir const desktop(DesktopModel::Directory());
    auto const unique = UniqueName(name);
    QFile file(desktop.filePath(unique));
    if (directory ? desktop.mkdir(unique) : file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return unique;
    QMessageBox::warning(nullptr, Translate("Desktop"), Translate("\"%1\" could not be created.").arg(unique));
    return {};
}

void FillDesktopMenu(QMenu& menu, Launcher& launcher, std::function<void(QString const&)> created, std::function<void()> refresh)
{
    auto const create = [created = std::move(created)](QString const& name, bool directory) {
        if (auto const unique = Create(name, directory); !unique.isEmpty() && created)
            created(unique);
    };
    menu.addAction(Translate("R&efresh"), [refresh] {
        if (refresh)
            refresh();
    });
    menu.addSeparator();
    auto* paste = menu.addAction(Translate("&Paste"), [] {
        QStringList arguments { QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--paste"), DesktopModel::Directory() };
        Launcher::Run(arguments);
    });
    auto const* clipboard = QApplication::clipboard()->mimeData();
    paste->setEnabled(clipboard && clipboard->hasUrls());
    menu.addAction(XdgPaths::IsSince("7") ? Translate("Paste &shortcut") : Translate("Paste &Shortcut"), [] {
        auto const* data = QApplication::clipboard()->mimeData();
        QStringList files;
        for (auto const& url : data ? data->urls() : QList<QUrl> {}) {
            if (url.isLocalFile())
                files << url.toLocalFile();
        }
        MakeShortcuts(files, DesktopModel::Directory());
    })->setEnabled(paste->isEnabled());
    menu.addAction(Translate("Open Command Pr&ompt Here"), [&launcher] { launcher.OpenTerminal(DesktopModel::Directory()); });
    menu.addSeparator();
    auto* added = menu.addMenu(Translate("Ne&w"));
    added->addAction(QIcon::fromTheme(QStringLiteral("folder")), Translate("&Folder"), [create] { create(Translate("New Folder"), true); });
    added->addSeparator();
    added->addAction(QIcon::fromTheme(QStringLiteral("text-x-generic")), Translate("&Text Document"), [create] { create(Translate("New Text Document.txt"), false); });
    menu.addSeparator();
    if (SlideShow::Instance().IsOn())
        menu.addAction(Translate("&Next desktop background"), [] { SlideShow::Instance().Next(); });
    if (XdgPaths::IsSince("7")) {
        menu.addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-display")), Translate("S&creen resolution"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/ScreenResolution") }); });
        menu.addAction(QIcon::fromTheme(QStringLiteral("sidebar")), Translate("&Gadgets"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Sidebar"), QStringLiteral("--gallery") }); });
    }
    if (XdgPaths::IsSince("Vista")) {
        menu.addAction(QIcon::fromTheme(QStringLiteral("preferences-desktop-theme")), Translate("P&ersonalize"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("control:/Personalization") }); });
        return;
    }
    menu.addAction(Translate("P&roperties"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/DisplaySettings") }); });
}

}

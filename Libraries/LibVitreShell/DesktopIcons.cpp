// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopIcons.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

namespace Vitre {

static constexpr char s_section[] = "DesktopIcons";

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::DesktopIcons", text); }

QList<DesktopIcon> DesktopIcon::All(ConfigFile const& settings)
{
    bool const isNew = XdgPaths::IsSince("Vista");
    QList<DesktopIcon> all {
        { Kind::Documents, "Documents", true, {}, isNew ? Tr("Documents") : Tr("My Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) },
        { Kind::Computer, "Computer", true, {}, isNew ? Tr("Computer") : Tr("My Computer"), QStringLiteral("computer:/") },
        { Kind::Home, "Home", false, {}, QDir::home().dirName(), QDir::homePath() },
        { Kind::ControlPanel, "ControlPanel", false, {}, Tr("Control Panel"), QStringLiteral("control:/") },
        { Kind::Trash, "Trash", true, {}, Tr("Recycle Bin"), QStringLiteral("trash:/") },
    };
    for (auto& icon : all) {
        icon.isShown = settings.GetBool(s_section, icon.id).value_or(icon.isShown);
        auto const name = QString::fromStdString(settings.Get(s_section, std::string(icon.id) + "Name").value_or(""));
        icon.name = name.trimmed().isEmpty() ? icon.usualName : name;
    }
    return all;
}

char const* DesktopIcon::PictureKey(Kind kind, bool isFull)
{
    switch (kind) {
    case Kind::Documents:
        return "DocumentsIcon";
    case Kind::Computer:
        return "ComputerIcon";
    case Kind::Home:
        return "HomeIcon";
    case Kind::ControlPanel:
        return "ControlPanelIcon";
    case Kind::Trash:
        break;
    }
    return isFull ? "TrashFullIcon" : "TrashIcon";
}

QIcon DesktopIcon::UsualPicture(Kind kind, bool isFull)
{
    switch (kind) {
    case Kind::Documents:
        return QIcon::fromTheme(QStringLiteral("my-documents"));
    case Kind::Computer:
        return QIcon::fromTheme(QStringLiteral("my-computer"));
    case Kind::Home:
        return QIcon::fromTheme(QStringLiteral("user-home"));
    case Kind::ControlPanel:
        return QIcon::fromTheme(QStringLiteral("preferences-system"));
    case Kind::Trash:
        break;
    }
    return QIcon::fromTheme(isFull ? QStringLiteral("user-trash-full") : QStringLiteral("user-trash"));
}

QIcon DesktopIcon::Picture(ConfigFile const& settings, Kind kind, bool isFull)
{
    if (auto const path = QString::fromStdString(settings.Get(s_section, PictureKey(kind, isFull)).value_or("")); !path.isEmpty()) {
        if (QPixmap const picture(path); !picture.isNull())
            return picture;
    }
    return UsualPicture(kind, isFull);
}

}

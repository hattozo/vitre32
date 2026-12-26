// SPDX-License-Identifier: BSD-2-Clause
#include "MakeShortcuts.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDir>
#include <QMessageBox>

namespace Vitre {

void MakeShortcuts(QStringList const& files, QString const& directory, QWidget* parent)
{
    auto const translate = [](char const* text) { return QCoreApplication::translate("MakeShortcuts", text); };
    for (auto const& file : files) {
        QFileInfo const target(file);
        auto const name = (XdgPaths::IsSince("Vista") ? translate("%1 - Shortcut") : translate("Shortcut to %1")).arg(target.fileName());
        auto path = QDir(directory).filePath(name);
        for (int i = 2; QFileInfo::exists(path) || QFileInfo(path).isSymLink(); ++i)
            path = QDir(directory).filePath(QStringLiteral("%1 (%2)").arg(name).arg(i));
        if (!QFile::link(target.absoluteFilePath(), path)) {
            QMessageBox::warning(parent, translate("Create Shortcut"), translate("\"%1\" could not be created.").arg(name));
            return;
        }
    }
}

}

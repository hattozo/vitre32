// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QObject>
#include <QStringList>

namespace Vitre {

// Browsers and other programs ask org.freedesktop.FileManager1 to show a file in its folder,
// and not the program that was chosen for folders. The bus would start whichever brings a
// file for that, such as Dolphin, so the taskbar has the name and starts the chosen one.
class FolderService final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")
public:
    FolderService();

public Q_SLOTS:
    // The names are given by the interface.
    void ShowFolders(QStringList const& addresses, QString const& startupId);
    void ShowItems(QStringList const& addresses, QString const& startupId);
    void ShowItemProperties(QStringList const& addresses, QString const& startupId);

private:
    static QStringList FilesIn(QStringList const& addresses);
};

}

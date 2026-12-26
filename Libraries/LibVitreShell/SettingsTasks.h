// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QString>
#include <QStringList>

namespace Vitre {

// Something that a page or program of the Control Panel can do, in the words of Windows,
// such as "Adjust the appearance and performance of Windows". The searches of the start
// menu and of the Control Panel find it by its name or by other words for it.
struct SettingsTask {
    QString name;
    QString applet; // to which it belongs: "Performance Options"
    QIcon icon;
    QStringList command; // a program of ours, and what it gets
    bool needsRoot { false };
    int rank { 0 }; // of a result: lower ones come first
};

// All that there are in this version of Windows
QList<SettingsTask> const& SettingsTasks();
// Those with all words, the best ones first. A word can be the beginning of one.
QList<SettingsTask> FindSettings(QString const& text);
void OpenSettings(SettingsTask const&);

}

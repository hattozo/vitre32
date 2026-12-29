// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>

#include <memory>

namespace Vitre {

// All of these run until they are closed.
bool SetUpBackup(QWidget* parent = nullptr);    // whether a backup was set up
void BackUpNow(QWidget* parent = nullptr);      // starts it, and returns once it has ended
void PauseSchedule(bool);                        // "Turn off schedule"
void ShowBackupDetails();                       // "Back Up Files", of the one that runs
void RestoreFiles(bool asksWhere);              // one's own, or first where the backup is
void MakeSystemImage();
void ManageSpace();
void MakeRepairDisc();
void ShowOldBackup(); // the window of Windows 2000 and XP

}

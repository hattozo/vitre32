// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

// Several people who are logged on at the same time, each on a console of
// their own. logind (or elogind) knows them, and does the switching.
namespace Vitre::SwitchUser {

// Whether there is a login screen to go to
bool IsAvailable();
// Goes there. It starts first if there is none, or only the one that this
// session came from, which has ended. The caller locks the screen before.
bool ShowLoginScreen();
// Asks the lock screen to lock this session, and only then to go there.
void LockAndLeave();

// The desktop of somebody who is already logged on at this screen, or nothing
QString SessionOf(QString const& login);
bool GoTo(QString const& session);
// Whether anybody but the user of this session is logged on
bool AreOthersLoggedOn();

// Somebody has logged on or off: `slot` is called without arguments.
void Watch(QObject* receiver, char const* slot);

}

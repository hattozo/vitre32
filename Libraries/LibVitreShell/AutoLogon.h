// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>
#include <QStringList>

namespace Vitre {

// Logging on by itself when the computer starts, which only our own login screen does. No
// password is kept anywhere: LogonManager needs none for whoever root has named.
struct AutoLogon {
    static bool IsPossible(); // whether this computer has our login screen
    static QString User();    // or nobody
    // What root has to run for that; nobody for an empty name
    static QStringList CommandFor(QString const& user);
};

}

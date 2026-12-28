// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>

class QWidget;

namespace Vitre {

// The people who have an account on this computer. The system's own commands make the
// changes, as root.
struct UserEntry {
    QString login;
    QString name;
    QString home;
    bool isAdministrator { false };
    bool isMe { false };

    static QList<UserEntry> All(); // the user first
    static UserEntry Find(QString const& login); // or the user, without a name
    static QString AdministratorGroup();         // whose members may become root
    // The short name for a full one, as all systems allow it, and nothing that a command
    // could take for an option. Empty if there is none.
    static QString LoginFor(QString const& name);
    static QStringList Pictures(); // that come with the ISO

    // Each asks for the password. False if nothing was changed.
    static bool Create(QWidget*, QString const& name, bool isAdministrator);
    bool Rename(QWidget*, QString const& name) const;
    bool SetAdministrator(QWidget*, bool) const;
    bool SetPicture(QWidget*, QImage const&) const; // one's own needs no password
    bool Delete(QWidget*, bool withFiles) const;
    // Of somebody else. `why` says what the system had against it.
    bool SetPassword(QWidget*, QString const& password, QString& why) const;
};

}

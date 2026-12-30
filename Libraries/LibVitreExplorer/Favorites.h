// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QList>
#include <QString>
#include <QStringList>

class QMimeData;

// The favorites at the left of Explorer and of the file dialog, since Windows Vista: folders,
// drives, libraries and other places, in the order that the user gave them.
namespace Vitre::Favorites {

struct Entry {
    QString place;
    QString name; // its own, or empty
    QString Name() const;
    QIcon Icon() const;
};

// Until the user changes something there, those of the version and of the menu Favorites.
// "recent:/" is only for the file dialog.
QList<Entry> All();
void Save(QList<Entry> const&);
void Restore();

bool CanBe(QString const& place); // whether it is there and can be one
// A shortcut to a program, which starts it. Windows only takes folders.
bool IsShortcut(QString const& place);
bool Has(QString const& place);
// Before another one, or at the end. One that is there already moves.
void Add(QStringList const& places, QString const& before = {});
void Remove(QString const& place);
void Rename(QString const& place, QString const& name);
void Sort();

// Places that aren't files, such as libraries, can be dragged, too.
QMimeData* MakeDrag(QStringList const& places);
QStringList PlacesOf(QMimeData const*); // those that can be one

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace Vitre {

// The libraries of Windows 7: a name for several folders, whose files are shown together.
// Those that the user has not changed are the four for documents, music, pictures and
// videos. All others are in Libraries.ini beside the settings.
struct Library {
    enum class Kind { General, Documents, Music, Pictures, Videos };

    QString key; // which stays when the name changes: "Documents", or a number
    QString name;
    QStringList folders; // the first is where new files go, unless `save` says another
    QString save;
    Kind kind { Kind::General };
    bool isShown { true }; // in the navigation pane

    QStringList Existing() const; // of the folders
    QString SaveFolder() const;
    QIcon Icon() const;
    // The name of its page in Explorer: "Library-Documents"
    QString Page() const { return QStringLiteral("Library-") + key; }

    static QList<Library> All();
    static QList<Library> Usual();
    static bool SaveAll(QList<Library> const&);
    static std::optional<Library> Find(QString const& key);
    static std::optional<Library> FindPage(QString const& page);
    // Replaces the one with this key, or adds it
    static bool Save(Library const&);
    static bool Remove(QString const& key);
    static Library MakeNew(QStringList const& folders = {}, QString const& name = {});
};

}

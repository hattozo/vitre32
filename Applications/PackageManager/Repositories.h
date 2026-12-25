// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <vector>

namespace Vitre {

// Where packages come from
struct Repository {
    QString manager; // id of the package manager
    QString name;
    QString title;   // for people, if there is one
    QString address; // or the file with the addresses
    bool isOn { true };
    bool isVital { false }; // the system can't be updated without it
    QString file;           // that says so; empty for Flatpak
    int position { 0 };     // the line there, counted from 0
    bool isOwn { false };   // of the user alone, for Flatpak
};

// What has to be done for one change. Nothing here does it.
struct RepositoryChange {
    QString error; // for the user; if not empty, the rest is
    struct File {
        QString path;
        QString before; // empty for a new one
        QString after;  // empty to delete it
    };
    QList<File> files;
    QStringList command; // instead of files, or after them
    bool needsRoot { true };
    // "- old" and "+ new" for all lines that differ
    QStringList Describe() const;
};

// What the user types for a new one. `more` is the key or the like.
struct NewRepository {
    QString name;
    QString address;
    QString more;
    bool allowUnsigned { false };
};

class RepositoryList {
public:
    virtual ~RepositoryList() = default;
    // For the id of a package manager; null if that can't be done here. All
    // files are looked for below `root`, for tests.
    static std::unique_ptr<RepositoryList> For(QString const& manager, QString const& root = {});

    virtual QList<Repository> Read() const = 0;
    virtual RepositoryChange Switch(Repository const&, bool on) const = 0;
    virtual RepositoryChange Remove(Repository const&) const = 0;
    virtual RepositoryChange Add(NewRepository const&) const = 0;

    // The questions for a new one. Empty if there is no such thing.
    virtual QString AddressHint() const = 0;
    virtual QString MoreLabel() const { return {}; }
    virtual bool CanAllowUnsigned() const { return false; }
    virtual bool NeedsName() const { return true; }
    // What the user has to do for new packages to appear; may be empty.
    virtual QString NoteAfterwards() const { return {}; }
};

}

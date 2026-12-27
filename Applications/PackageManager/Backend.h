// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace Vitre {

struct Package {
    QString id;    // as the package manager calls it
    QString title; // for people; the same as the id if there is nothing better
    QString version;
    QString newVersion; // of an update
    QString summary;
    QString source; // the repository, or for Flatpak the installation
    qint64 size { -1 };
    bool isInstalled { false };
    bool isExplicit { false }; // someone wanted it, and not another package
    bool isProgram { false }; // has an entry in the start menu
    QString icon;
};

// One line of what will happen.
struct PackageChange {
    enum class Kind { Install, Upgrade, Remove } kind { Kind::Install };
    QString name;
    QString version;
    qint64 size { -1 };
};

// A package manager. This only knows which commands to run and how to read their
// output, so that it can be tested without one. All commands run in the
// language "C", and nothing here changes anything.
class PackageBackend {
public:
    // The ids for InstallFiles are paths. Remove also takes what nothing else needs any more and nobody asked for.
    enum class Action { Install, Remove, RemoveOnly, InstallFiles, UpdateAll, Refresh };

    virtual ~PackageBackend() = default;

    // Those whose program is installed. The one of the system comes first.
    static std::vector<std::unique_ptr<PackageBackend>> Available();
    // By its name; for tests.
    static std::unique_ptr<PackageBackend> Create(QString const& id);

    virtual QString Id() const = 0; // "pacman"
    virtual QString Name() const = 0;
    // The one that knows what is installed, if that is another one
    virtual QString Database() const { return Id(); }
    // Of the files that it can install
    virtual QStringList FileEndings() const = 0;
    // Whether RemoveOnly is any different
    virtual bool CanKeepDependencies() const { return false; }

    virtual QStringList ListInstalled() const = 0;
    virtual QList<Package> ParseInstalled(QByteArray const&) const = 0;
    // The names of those that were not only installed for others. Empty if that
    // is known already, or not at all.
    virtual QStringList ListExplicit() const { return {}; }
    virtual QStringList ParseExplicit(QByteArray const&) const; // one in each line
    virtual bool KnowsExplicit() const { return !ListExplicit().isEmpty(); }
    virtual QStringList Search(QString const& text) const = 0;
    virtual QList<Package> ParseFound(QByteArray const&) const = 0;
    // What is newer than the installed ones, as far as is known since Refresh.
    virtual QStringList ListUpdates() const = 0;
    virtual QList<Package> ParseUpdates(QByteArray const&) const = 0;
    // Which packages these files belong to. Empty if every package is a program.
    virtual QStringList FindOwners(QStringList const& /*files*/) const { return {}; }
    virtual QHash<QString, QString> ParseOwners(QByteArray const&) const { return {}; } // from the file
    // More about a package, as lines of "Name : value".
    virtual QStringList Describe(Package const&) const = 0;
    virtual QString ParseDescription(QByteArray const& text) const { return QString::fromUtf8(text).trimmed(); }

    // What an action would do. All packages come from the same source, and there
    // are none for UpdateAll and Refresh. Empty if that can't be known before.
    virtual QStringList Simulate(Action, QList<Package> const&) const { return {}; }
    virtual QList<PackageChange> ParseSimulation(QByteArray const&) const { return {}; }
    virtual bool SimulationNeedsRoot() const { return false; }

    // Empty if there is nothing to do, such as when updates are looked for
    // without that.
    virtual QStringList Perform(Action, QList<Package> const&) const = 0;
    virtual bool NeedsRoot(Action, QList<Package> const&) const { return true; }
    // What builds the packages of the last simulation. The user should read it first, as
    // nobody else has.
    virtual QStringList BuildFiles() const { return {}; }
    // Nothing works any more without these.
    virtual QStringList Vital() const { return {}; }
};

// "9.59 MiB", "120.3 MB", "1,234 k". -1 if it is none.
qint64 ParseSize(QString const&);
// "name-1.2-r3" into both parts, at the last dash before a digit.
std::pair<QString, QString> SplitVersion(QString const&);

}

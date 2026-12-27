// SPDX-License-Identifier: BSD-2-Clause
#include "Backend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <optional>
#include <pwd.h>
#include <unistd.h>

namespace Vitre {

using Kind = PackageChange::Kind;

qint64 ParseSize(QString const& text)
{
    static QRegularExpression const s_size(QStringLiteral("^\\s*([0-9][0-9.,]*)\\s*([kKMGT]?)i?[bB]?(?:ytes)?\\s*$"));
    auto const match = s_size.match(QString(text).replace(QChar(0xa0), QLatin1Char(' ')));
    if (!match.hasMatch())
        return -1;
    bool ok = false;
    double const value = match.captured(1).remove(QLatin1Char(',')).toDouble(&ok);
    auto const unit = match.captured(2).toUpper();
    int const power = unit.isEmpty() ? 0 : int(QStringLiteral("KMGT").indexOf(unit)) + 1;
    return ok ? qint64(value * double(1ll << (10 * power))) : -1;
}

std::pair<QString, QString> SplitVersion(QString const& text)
{
    // From the left, as versions may have dashes: "font-1-2.0" is rare enough.
    static QRegularExpression const s_version(QStringLiteral("^(.+?)-(v?[0-9][^-]*(?:-r[0-9]+)?[^-]*)$"));
    auto const match = s_version.match(text);
    return match.hasMatch() ? std::pair(match.captured(1), match.captured(2)) : std::pair(text, QString());
}

namespace {

QStringList Lines(QByteArray const& text) { return QString::fromUtf8(text).split(QLatin1Char('\n'), Qt::SkipEmptyParts); }

bool Exists(char const* program) { return !QStandardPaths::findExecutable(QLatin1String(program)).isEmpty(); }

Package Make(QString const& id, QString const& version, QString const& summary = {})
{
    Package package;
    package.id = package.title = id;
    package.version = version;
    package.summary = summary;
    return package;
}

QStringList Ids(QList<Package> const& packages)
{
    QStringList ids;
    for (auto const& package : packages)
        ids << package.id;
    return ids;
}

// Lines with fields between tabs
QList<QStringList> Fields(QByteArray const& text, int least)
{
    QList<QStringList> rows;
    for (auto const& line : Lines(text)) {
        if (auto fields = line.split(QLatin1Char('\t')); fields.size() >= least)
            rows << fields;
    }
    return rows;
}

QStringList Escaped(QString const& text)
{
    // Every word has to match, and none is a pattern.
    static QRegularExpression const s_special(QStringLiteral("([][\\\\.*+?^$(){}|])"));
    auto words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (auto& word : words)
        word.replace(s_special, QStringLiteral("\\\\1"));
    return words;
}

class Pacman final : public PackageBackend {
public:
    QString Id() const override { return QStringLiteral("pacman"); }
    QStringList FileEndings() const override { return { ".pkg.tar.zst", ".pkg.tar.xz", ".pkg.tar.gz", ".pkg.tar.lz4", ".pkg.tar" }; }
    bool CanKeepDependencies() const override { return true; }
    QString Name() const override { return QStringLiteral("Arch Linux (pacman)"); }
    bool KnowsExplicit() const override { return true; } // from the list

    QStringList ListInstalled() const override { return { "pacman", "-Qi" }; }
    QList<Package> ParseInstalled(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            auto const colon = line.indexOf(QLatin1String(" : "));
            if (colon < 0)
                continue;
            auto const key = line.left(colon).trimmed();
            auto const value = line.mid(colon + 3).trimmed();
            if (key == QLatin1String("Name")) {
                packages << Make(value, {});
                packages.last().isInstalled = true;
            } else if (packages.isEmpty()) {
                continue;
            } else if (key == QLatin1String("Version")) {
                packages.last().version = value;
            } else if (key == QLatin1String("Description")) {
                packages.last().summary = value;
            } else if (key == QLatin1String("Installed Size")) {
                packages.last().size = ParseSize(value);
            } else if (key == QLatin1String("Install Reason")) {
                packages.last().isExplicit = value.startsWith(QLatin1String("Explicitly"));
            }
        }
        return packages;
    }
    QStringList Search(QString const& text) const override { return QStringList { "pacman", "-Ss", "--" } + Escaped(text); }
    QList<Package> ParseFound(QByteArray const& text) const override
    {
        static QRegularExpression const s_title(QStringLiteral("^([^/\\s]+)/(\\S+) (\\S+)(.*)$"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (line.startsWith(QLatin1Char(' '))) {
                if (!packages.isEmpty())
                    packages.last().summary = line.trimmed();
            } else if (auto const match = s_title.match(line); match.hasMatch()) {
                packages << Make(match.captured(2), match.captured(3));
                packages.last().source = match.captured(1);
                packages.last().isInstalled = match.captured(4).contains(QLatin1String("[installed"));
            }
        }
        return packages;
    }
    // The first looks for new ones in a database of its own. That of the system
    // must only be renewed together with all packages.
    QStringList ListUpdates() const override { return Exists("checkupdates") ? QStringList { "checkupdates", "--nocolor" } : QStringList { "pacman", "-Qu" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        static QRegularExpression const s_update(QStringLiteral("^(\\S+) (\\S+) -> (\\S+)$"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (auto const match = s_update.match(line); match.hasMatch()) { // not those that are "[ignored]"
                packages << Make(match.captured(1), match.captured(2));
                packages.last().newVersion = match.captured(3);
                packages.last().isInstalled = true;
            }
        }
        return packages;
    }
    QStringList FindOwners(QStringList const& files) const override { return QStringList { "pacman", "-Qo", "--" } + files; }
    QHash<QString, QString> ParseOwners(QByteArray const& text) const override
    {
        QHash<QString, QString> owners;
        for (auto const& line : Lines(text)) {
            if (auto const at = line.indexOf(QLatin1String(" is owned by ")); at > 0)
                owners.insert(line.left(at), line.mid(at + 13).section(QLatin1Char(' '), 0, 0));
        }
        return owners;
    }
    QStringList Describe(Package const& package) const override { return { "pacman", package.isInstalled ? "-Qi" : "-Si", "--", package.id }; }
    QStringList Simulate(Action action, QList<Package> const& packages) const override
    {
        QStringList const print { "--print", "--print-format", "%n\t%v\t%s\t%r" };
        switch (action) {
        case Action::InstallFiles:
            return QStringList { "pacman", "-U" } + print + QStringList { "--" } + Ids(packages);
        case Action::Install:
            return QStringList { "pacman", "-S" } + print + QStringList { "--" } + Ids(packages);
        case Action::Remove:
        case Action::RemoveOnly:
            return QStringList { "pacman", action == Action::Remove ? "-Rs" : "-R" } + print + QStringList { "--" } + Ids(packages);
        case Action::UpdateAll: {
            // With what checkupdates has found
            auto const database = qEnvironmentVariable("CHECKUPDATES_DB", qEnvironmentVariable("TMPDIR", QStringLiteral("/tmp")) + QStringLiteral("/checkup-db-") + QString::number(::getuid()));
            QStringList command { "pacman", "-Su" };
            if (Exists("checkupdates") && QDir(database + QStringLiteral("/sync")).exists())
                command << QStringLiteral("--dbpath") << database;
            return command + print;
        }
        case Action::Refresh:
            break;
        }
        return {};
    }
    // Which of them are there already is for the caller to say.
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override
    {
        QList<PackageChange> changes;
        for (auto const& fields : Fields(text, 3))
            changes << PackageChange { fields.value(3) == QLatin1String("local") ? Kind::Remove : Kind::Install, fields[0], fields[1], ParseSize(fields[2]) };
        return changes;
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        switch (action) {
        case Action::InstallFiles:
            return QStringList { "pacman", "-U", "--noconfirm", "--noprogressbar", "--color", "never", "--" } + Ids(packages);
        case Action::Install:
            return QStringList { "pacman", "-S", "--noconfirm", "--noprogressbar", "--color", "never", "--" } + Ids(packages);
        case Action::Remove:
        case Action::RemoveOnly:
            return QStringList { "pacman", action == Action::Remove ? "-Rs" : "-R", "--noconfirm", "--noprogressbar", "--color", "never", "--" } + Ids(packages);
        case Action::UpdateAll:
            return { "pacman", "-Syu", "--noconfirm", "--noprogressbar", "--color", "never" };
        case Action::Refresh:
            break;
        }
        return {};
    }
    QStringList Vital() const override { return { "pacman", "glibc", "bash", "systemd", "filesystem", "linux", "sudo", "greetd" }; }
};

// What other users of Arch Linux offer: not packages, but scripts that build them. The list
// of what is installed is pacman's, which also removes them.
class Aur final : public PackageBackend {
public:
    QString Id() const override { return QStringLiteral("aur"); }
    QString Name() const override { return QStringLiteral("AUR"); }
    QString Database() const override { return QStringLiteral("pacman"); }
    QStringList FileEndings() const override { return {}; }

    QStringList ListInstalled() const override { return {}; }
    QList<Package> ParseInstalled(QByteArray const&) const override { return {}; }
    // It looks for one word in names and descriptions. That is the longest one, and the
    // others have to fit as well.
    QStringList Search(QString const& text) const override
    {
        m_words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        auto const longest = std::ranges::max_element(m_words, {}, [](auto const& word) { return word.size(); });
        if (longest == m_words.end() || longest->size() < 2)
            return {};
        return { "curl", "-fsS", "--max-time", "20", Address() + QStringLiteral("/rpc/v5/search/%1?by=name-desc").arg(QString::fromLatin1(QUrl::toPercentEncoding(*longest))) };
    }
    QList<Package> ParseFound(QByteArray const& text) const override
    {
        auto results = QJsonDocument::fromJson(text).object().value(QLatin1String("results")).toArray().toVariantList();
        // What most use comes first.
        std::ranges::stable_sort(results, std::ranges::greater {}, [](QVariant const& result) { return result.toMap().value(QStringLiteral("Popularity")).toDouble(); });
        QList<Package> packages;
        for (auto const& result : std::as_const(results)) {
            auto const map = result.toMap();
            auto package = Make(map.value(QStringLiteral("Name")).toString(), map.value(QStringLiteral("Version")).toString(), map.value(QStringLiteral("Description")).toString());
            package.source = QStringLiteral("AUR");
            if (std::ranges::all_of(m_words, [&](auto const& word) { return package.id.contains(word, Qt::CaseInsensitive) || package.summary.contains(word, Qt::CaseInsensitive); }))
                packages << package;
            if (packages.size() >= 500)
                break;
        }
        return packages;
    }
    QStringList ListUpdates() const override { return { Tool(), "updates" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        auto packages = Pacman().ParseUpdates(text);
        for (auto& package : packages)
            package.source = QStringLiteral("AUR");
        return packages;
    }
    QStringList Describe(Package const& package) const override { return { "curl", "-fsS", "--max-time", "20", "--get", "--data-urlencode", "arg[]=" + package.id, Address() + QStringLiteral("/rpc/v5/info") }; }
    QString ParseDescription(QByteArray const& text) const override
    {
        auto const about = QJsonDocument::fromJson(text).object().value(QLatin1String("results")).toArray().first().toObject();
        QString lines;
        auto const add = [&](char const* name, QString const& value) {
            if (!value.isEmpty())
                lines += QStringLiteral("%1 : %2\n").arg(QLatin1String(name), -15).arg(value);
        };
        auto const list = [&](char const* key) {
            QStringList all;
            for (auto const& value : about.value(QLatin1String(key)).toArray())
                all << value.toString();
            return all.join(QLatin1String("  "));
        };
        auto const day = [&](char const* key) {
            auto const seconds = about.value(QLatin1String(key)).toInteger();
            return seconds > 0 ? QDateTime::fromSecsSinceEpoch(seconds).toString(QStringLiteral("yyyy-MM-dd")) : QString();
        };
        add("Name", about.value(QLatin1String("Name")).toString());
        add("Version", about.value(QLatin1String("Version")).toString());
        add("Description", about.value(QLatin1String("Description")).toString());
        add("URL", about.value(QLatin1String("URL")).toString());
        add("Licenses", list("License"));
        add("Depends On", list("Depends"));
        add("Needed to Build", list("MakeDepends"));
        add("Conflicts With", list("Conflicts"));
        add("Maintainer", about.value(QLatin1String("Maintainer")).toString(QStringLiteral("nobody")));
        add("Votes", QString::number(about.value(QLatin1String("NumVotes")).toInt()));
        add("Last Changed", day("LastModified"));
        add("Out of Date", day("OutOfDate"));
        return lines.trimmed();
    }
    // Fetches the build files, but runs nothing of them.
    QStringList Simulate(Action action, QList<Package> const& packages) const override
    {
        return action == Action::Install || action == Action::UpdateAll ? QStringList { Tool(), "plan", Cache() } + Ids(packages) : QStringList {};
    }
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override { return Pacman().ParseSimulation(text); }
    QStringList Perform(Action action, QList<Package> const&) const override
    {
        auto const* user = ::getpwuid(::getuid());
        return (action == Action::Install || action == Action::UpdateAll) && user ? QStringList { Tool(), "build", Cache(), QString::fromLocal8Bit(user->pw_name) } : QStringList {};
    }
    QStringList BuildFiles() const override
    {
        QStringList files;
        QFile plan(Cache() + QStringLiteral("/plan"));
        if (!plan.open(QIODevice::ReadOnly))
            return {};
        for (auto const& line : Lines(plan.readAll())) {
            auto const words = line.split(QLatin1Char(' '));
            if (words.size() < 3)
                continue; // of the repositories
            QDir const directory(Cache() + QLatin1Char('/') + words[1]);
            for (auto const& file : directory.entryList({ QStringLiteral("PKGBUILD"), QStringLiteral("*.install") }, QDir::Files))
                files << directory.filePath(file);
        }
        files.removeDuplicates();
        return files;
    }

private:
    static QString Address() { return qEnvironmentVariable("VITRE_TEST_AUR", QStringLiteral("https://aur.archlinux.org")); }
    static QString Tool() { return QCoreApplication::applicationDirPath() + QStringLiteral("/AurTool"); }
    static QString Cache() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/Vitre32/AUR"); }
    mutable QStringList m_words; // of the last search
};

class Apt final : public PackageBackend {
public:
    QString Id() const override { return QStringLiteral("apt"); }
    QStringList FileEndings() const override { return { ".deb" }; }
    bool CanKeepDependencies() const override { return true; }
    QString Name() const override { return QStringLiteral("Debian (apt)"); }
    QStringList ListExplicit() const override { return { "apt-mark", "showmanual" }; }

    QStringList ListInstalled() const override { return { "dpkg-query", "-W", "-f", "${db:Status-Abbrev}\\t${Package}\\t${Version}\\t${Installed-Size}\\t${binary:Summary}\\n" }; }
    QList<Package> ParseInstalled(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& fields : Fields(text, 5)) {
            if (!fields[0].startsWith(QLatin1String("ii")))
                continue;
            packages << Make(fields[1], fields[2], fields[4]);
            packages.last().size = fields[3].toLongLong() * 1024;
            packages.last().isInstalled = true;
        }
        return packages;
    }
    QStringList Search(QString const& text) const override { return QStringList { "apt-cache", "search", "--" } + Escaped(text); }
    QList<Package> ParseFound(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (auto const dash = line.indexOf(QLatin1String(" - ")); dash > 0)
                packages << Make(line.left(dash), {}, line.mid(dash + 3));
        }
        return packages;
    }
    QStringList ListUpdates() const override { return Simulate(Action::UpdateAll, {}); }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        // Inst name [old] (new Debian:testing [amd64])
        static QRegularExpression const s_update(QStringLiteral("^Inst (\\S+) \\[([^\\]]+)\\] \\((\\S+)"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (auto const match = s_update.match(line); match.hasMatch()) {
                packages << Make(match.captured(1), match.captured(2));
                packages.last().newVersion = match.captured(3);
                packages.last().isInstalled = true;
            }
        }
        return packages;
    }
    QStringList FindOwners(QStringList const& files) const override { return QStringList { "dpkg-query", "-S", "--" } + files; }
    QHash<QString, QString> ParseOwners(QByteArray const& text) const override
    {
        QHash<QString, QString> owners;
        for (auto const& line : Lines(text)) {
            if (auto const at = line.indexOf(QLatin1String(": /")); at > 0)
                owners.insert(line.mid(at + 2), line.left(at).section(QLatin1Char(','), 0, 0).section(QLatin1Char(':'), 0, 0));
        }
        return owners;
    }
    QStringList Describe(Package const& package) const override { return { "apt-cache", "show", "--no-all-versions", "--", package.id }; }
    QStringList Simulate(Action action, QList<Package> const& packages) const override
    {
        QStringList const quiet { "apt-get", "-s", "-q", "-o", "Debug::NoLocking=true" };
        switch (action) {
        case Action::InstallFiles: // a path is as good as a name
        case Action::Install:
            return quiet + QStringList { "install", "--" } + Ids(packages);
        case Action::RemoveOnly:
            return quiet + QStringList { "remove", "--no-auto-remove", "--" } + Ids(packages);
        case Action::Remove:
            return quiet + QStringList { "remove", "--auto-remove", "--" } + Ids(packages);
        case Action::UpdateAll:
            return quiet + QStringList { "upgrade", "--with-new-pkgs" };
        case Action::Refresh:
            break;
        }
        return {};
    }
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override
    {
        static QRegularExpression const s_install(QStringLiteral("^Inst (\\S+) (\\[[^\\]]+\\] )?\\((\\S+)"));
        static QRegularExpression const s_remove(QStringLiteral("^(?:Remv|Purg) (\\S+) \\[([^\\]]+)\\]"));
        QList<PackageChange> changes;
        for (auto const& line : Lines(text)) {
            if (auto const match = s_install.match(line); match.hasMatch())
                changes << PackageChange { match.captured(2).isEmpty() ? Kind::Install : Kind::Upgrade, match.captured(1), match.captured(3) };
            else if (auto const gone = s_remove.match(line); gone.hasMatch())
                changes << PackageChange { Kind::Remove, gone.captured(1), gone.captured(2) };
        }
        return changes;
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        // Settings that the user changed stay.
        QStringList const command { "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "-y", "-q", "-o", "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold" };
        switch (action) {
        case Action::InstallFiles:
        case Action::Install:
            return command + QStringList { "install", "--" } + Ids(packages);
        case Action::RemoveOnly:
            return command + QStringList { "remove", "--no-auto-remove", "--" } + Ids(packages);
        case Action::Remove:
            return command + QStringList { "remove", "--auto-remove", "--" } + Ids(packages);
        case Action::UpdateAll:
            return command + QStringList { "upgrade", "--with-new-pkgs" };
        case Action::Refresh:
            return { "apt-get", "-q", "update" };
        }
        return {};
    }
    QStringList Vital() const override { return { "apt", "dpkg", "libc6", "bash", "systemd", "sudo", "greetd" }; }
};

// What Fedora and openSUSE have in common
class Rpm : public PackageBackend {
public:
    QStringList ListInstalled() const override { return { "rpm", "-qa", "--qf", "%{NAME}\\t%{VERSION}-%{RELEASE}\\t%{SIZE}\\t%{SUMMARY}\\n" }; }
    QList<Package> ParseInstalled(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& fields : Fields(text, 4)) {
            if (fields[0] == QLatin1String("gpg-pubkey"))
                continue;
            packages << Make(fields[0], fields[1], fields[3]);
            packages.last().size = fields[2].toLongLong();
            packages.last().isInstalled = true;
        }
        return packages;
    }
    // In the order of the files, one line for each
    QStringList FindOwners(QStringList const& files) const override
    {
        return QStringList { "sh", "-c", "for f; do printf '%s\\t' \"$f\"; rpm -qf --qf '%{NAME}\\n' -- \"$f\" | head -n 1; done", "sh" } + files;
    }
    QHash<QString, QString> ParseOwners(QByteArray const& text) const override
    {
        QHash<QString, QString> owners;
        for (auto const& fields : Fields(text, 2)) {
            if (!fields[1].contains(QLatin1Char(' '))) // "file ... is not owned by any package"
                owners.insert(fields[0], fields[1]);
        }
        return owners;
    }
    bool SimulationNeedsRoot() const override { return true; }
    QStringList Vital() const override { return { "rpm", "dnf", "dnf5", "zypper", "glibc", "bash", "systemd", "sudo", "greetd" }; }
};

class Dnf final : public Rpm {
public:
    QString Id() const override { return QStringLiteral("dnf"); }
    QStringList FileEndings() const override { return { ".rpm" }; }
    bool CanKeepDependencies() const override { return true; }
    QString Name() const override { return QStringLiteral("Fedora (dnf)"); }
    QStringList ListExplicit() const override { return { "dnf", "-q", "repoquery", "--userinstalled", "--qf", "%{name}\n" }; }

    QStringList Search(QString const& text) const override { return QStringList { "dnf", "-q", "search", "--" } + text.split(QLatin1Char(' '), Qt::SkipEmptyParts); }
    QList<Package> ParseFound(QByteArray const& text) const override
    {
        static QRegularExpression const s_found(QStringLiteral("^\\s*(\\S+)\\.(?:x86_64|noarch|aarch64|i686|ppc64le|s390x)\\s*[:\\t ]\\s*(.*)$"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (auto const match = s_found.match(line); match.hasMatch())
                packages << Make(match.captured(1), {}, match.captured(2).trimmed());
        }
        return packages;
    }
    QStringList ListUpdates() const override { return { "dnf", "-q", "check-upgrade" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        static QRegularExpression const s_update(QStringLiteral("^(\\S+)\\.(?:x86_64|noarch|aarch64|i686|ppc64le|s390x)\\s+(\\S+)\\s+(\\S+)\\s*$"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (line.startsWith(QLatin1String("Obsoleting")))
                break;
            if (auto const match = s_update.match(line); match.hasMatch()) {
                packages << Make(match.captured(1), {});
                packages.last().newVersion = match.captured(2);
                packages.last().source = match.captured(3);
                packages.last().isInstalled = true;
            }
        }
        return packages;
    }
    QStringList Describe(Package const& package) const override { return { "dnf", "-q", "info", "--", package.id }; }
    QStringList Simulate(Action action, QList<Package> const& packages) const override
    {
        auto command = Command(action, packages, QStringLiteral("--assumeno"));
        return action == Action::Refresh ? QStringList {} : command;
    }
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override
    {
        static QRegularExpression const s_row(QStringLiteral("^ (\\S+)\\s+(?:x86_64|noarch|aarch64|i686|ppc64le|s390x)\\s+(\\S+)\\s+(\\S+)\\s+([0-9.,]+ ?\\S*)\\s*$"));
        QList<PackageChange> changes;
        auto kind = Kind::Install;
        bool counts = false; // not "Skipping:" and the like, nor what is replaced
        for (auto const& line : Lines(text)) {
            if (line.endsWith(QLatin1Char(':')) && !line.startsWith(QLatin1Char(' '))) {
                counts = true;
                if (line.startsWith(QLatin1String("Installing")) || line.startsWith(QLatin1String("Reinstalling")))
                    kind = Kind::Install;
                else if (line.startsWith(QLatin1String("Upgrading")) || line.startsWith(QLatin1String("Downgrading")))
                    kind = Kind::Upgrade;
                else if (line.startsWith(QLatin1String("Removing")))
                    kind = Kind::Remove;
                else
                    counts = false;
            } else if (auto const match = s_row.match(line); counts && match.hasMatch()) {
                changes << PackageChange { kind, match.captured(1), match.captured(2), ParseSize(match.captured(4)) };
            }
        }
        return changes;
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        return action == Action::Refresh ? QStringList {} : Command(action, packages, QStringLiteral("-y")); // it does so by itself
    }

private:
    static QStringList Command(Action action, QList<Package> const& packages, QString const& answer)
    {
        if (action == Action::UpdateAll)
            return { "dnf", answer, "upgrade" };
        // Versions 4 and 5 have different options for this, but the same setting.
        if (action == Action::RemoveOnly)
            return QStringList { "dnf", answer, "--setopt=clean_requirements_on_remove=False", "remove", "--" } + Ids(packages);
        return QStringList { "dnf", answer, action == Action::Remove ? "remove" : "install", "--" } + Ids(packages);
    }
};

class Zypper final : public Rpm {
public:
    QString Id() const override { return QStringLiteral("zypper"); }
    QStringList FileEndings() const override { return { ".rpm" }; }
    bool CanKeepDependencies() const override { return true; }
    QString Name() const override { return QStringLiteral("openSUSE (zypper)"); }
    QStringList ListExplicit() const override { return { "zypper", "--non-interactive", "--no-refresh", "packages", "--userinstalled" }; }
    QStringList ParseExplicit(QByteArray const& text) const override
    {
        // S | Repository | Name | Version | Arch
        QStringList names;
        for (auto const& line : Lines(text)) {
            if (line.startsWith(QLatin1Char('i')))
                names << line.section(QLatin1Char('|'), 2, 2).trimmed();
        }
        return names;
    }

    QStringList Search(QString const& text) const override
    {
        return QStringList { "zypper", "--non-interactive", "--no-refresh", "--xmlout", "search", "--type", "package", "--match-all", "--" } + text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    }
    QList<Package> ParseFound(QByteArray const& text) const override
    {
        QList<Package> packages;
        ForEach(text, "solvable", [&](auto const& attributes, auto const&) {
            packages << Make(attributes.value(QLatin1String("name")).toString(), {}, attributes.value(QLatin1String("summary")).toString());
            packages.last().isInstalled = attributes.value(QLatin1String("status")) == QLatin1String("installed");
        });
        return packages;
    }
    QStringList ListUpdates() const override { return { "zypper", "--non-interactive", "--no-refresh", "--xmlout", "list-updates" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        QList<Package> packages;
        ForEach(text, "update", [&](auto const& attributes, auto const&) {
            packages << Make(attributes.value(QLatin1String("name")).toString(), attributes.value(QLatin1String("edition-old")).toString());
            packages.last().newVersion = attributes.value(QLatin1String("edition")).toString();
            packages.last().isInstalled = true;
        });
        return packages;
    }
    QStringList Describe(Package const& package) const override { return { "zypper", "--non-interactive", "--no-refresh", "info", "--", package.id }; }
    QStringList Simulate(Action action, QList<Package> const& packages) const override { return action == Action::Refresh ? QStringList {} : Command(action, packages, true); }
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override
    {
        QList<PackageChange> changes;
        ForEach(text, "solvable", [&](auto const& attributes, QString const& around) {
            auto const kind = around == QLatin1String("to-remove") ? Kind::Remove : around.startsWith(QLatin1String("to-upgrade")) || around == QLatin1String("to-downgrade") ? Kind::Upgrade : Kind::Install;
            if (around.startsWith(QLatin1String("to-")))
                changes << PackageChange { kind, attributes.value(QLatin1String("name")).toString(), attributes.value(QLatin1String("edition")).toString() };
        });
        return changes;
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        return action == Action::Refresh ? QStringList { "zypper", "--non-interactive", "refresh" } : Command(action, packages, false);
    }

private:
    static QStringList Command(Action action, QList<Package> const& packages, bool onlyTry)
    {
        QStringList command { "zypper", "--non-interactive" };
        if (onlyTry)
            command << QStringLiteral("--xmlout");
        command << (action == Action::Install || action == Action::InstallFiles ? "install" : action == Action::UpdateAll ? "update" : "remove");
        if (onlyTry)
            command << QStringLiteral("--dry-run");
        if (action == Action::Remove)
            command << QStringLiteral("--clean-deps");
        if (action == Action::RemoveOnly)
            command << QStringLiteral("--no-clean-deps");
        if (action != Action::UpdateAll)
            command = command + QStringList { "--" } + Ids(packages);
        return command;
    }
    template<typename Function>
    static void ForEach(QByteArray const& text, char const* element, Function const& function)
    {
        QXmlStreamReader xml(text);
        QStringList around;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement()) {
                if (xml.name() == QLatin1String(element))
                    function(xml.attributes(), around.isEmpty() ? QString() : around.last());
                around << xml.name().toString();
            } else if (xml.isEndElement() && !around.isEmpty()) {
                around.removeLast();
            }
        }
    }
};

class Apk final : public PackageBackend {
public:
    QString Id() const override { return QStringLiteral("apk"); }
    QStringList FileEndings() const override { return { ".apk" }; }
    QString Name() const override { return QStringLiteral("Alpine Linux (apk)"); }
    QStringList ListExplicit() const override { return { "cat", "/etc/apk/world" }; }
    QStringList ParseExplicit(QByteArray const& text) const override
    {
        static QRegularExpression const s_condition(QStringLiteral("[<>=~@].*$"));
        auto names = Lines(text);
        for (auto& name : names)
            name.remove(s_condition);
        return names;
    }

    QStringList ListInstalled() const override { return { "apk", "info", "-v", "-d" }; }
    // "bash-5.2-r0 description:" and then the text
    QList<Package> ParseInstalled(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (line.endsWith(QLatin1String(" description:"))) {
                auto const [name, version] = SplitVersion(line.section(QLatin1Char(' '), 0, 0));
                packages << Make(name, version);
                packages.last().isInstalled = true;
            } else if (!packages.isEmpty() && packages.last().summary.isEmpty()) {
                packages.last().summary = line.trimmed();
            }
        }
        return packages;
    }
    QStringList Search(QString const& text) const override { return { "apk", "search", "-v", "--", QStringLiteral("*%1*").arg(text.simplified().replace(QLatin1Char(' '), QLatin1Char('*'))) }; }
    QList<Package> ParseFound(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            auto const [name, version] = SplitVersion(line.section(QLatin1String(" - "), 0, 0).trimmed());
            if (!version.isEmpty())
                packages << Make(name, version, line.section(QLatin1String(" - "), 1));
        }
        return packages;
    }
    QStringList ListUpdates() const override { return { "apk", "version", "-l", "<" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            auto const at = line.indexOf(QLatin1String(" < "));
            if (at < 0)
                continue;
            auto const [name, version] = SplitVersion(line.left(at).trimmed());
            packages << Make(name, version);
            packages.last().newVersion = line.mid(at + 3).trimmed();
            packages.last().isInstalled = true;
        }
        return packages;
    }
    QStringList FindOwners(QStringList const& files) const override { return QStringList { "apk", "info", "-W" } + files; }
    QHash<QString, QString> ParseOwners(QByteArray const& text) const override
    {
        QHash<QString, QString> owners;
        for (auto const& line : Lines(text)) {
            if (auto const at = line.indexOf(QLatin1String(" is owned by ")); at > 0)
                owners.insert(line.left(at), SplitVersion(line.mid(at + 13).trimmed()).first);
        }
        return owners;
    }
    QStringList Describe(Package const& package) const override { return { "apk", "info", "-a", package.id }; }
    QStringList Simulate(Action action, QList<Package> const& packages) const override
    {
        auto command = Perform(action, packages);
        if (action == Action::Refresh)
            return {};
        command.insert(2, QStringLiteral("--simulate"));
        return command;
    }
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override
    {
        static QRegularExpression const s_step(QStringLiteral("^\\(\\d+/\\d+\\) (Installing|Upgrading|Downgrading|Purging|Replacing) (\\S+) \\((?:\\S+ -> )?(\\S+)\\)"));
        QList<PackageChange> changes;
        for (auto const& line : Lines(text)) {
            if (auto const match = s_step.match(line); match.hasMatch()) {
                auto const what = match.captured(1);
                changes << PackageChange { what == QLatin1String("Installing") ? Kind::Install : what == QLatin1String("Purging") ? Kind::Remove : Kind::Upgrade, match.captured(2), match.captured(3) };
            }
        }
        return changes;
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        switch (action) {
        case Action::InstallFiles:
            return QStringList { "apk", "add", "--allow-untrusted" } + Ids(packages);
        case Action::Install:
            return QStringList { "apk", "add" } + Ids(packages);
        case Action::Remove:
        case Action::RemoveOnly:
            return QStringList { "apk", "del" } + Ids(packages);
        case Action::UpdateAll:
            return { "apk", "upgrade" };
        case Action::Refresh:
            return { "apk", "update" };
        }
        return {};
    }
    QStringList Vital() const override { return { "apk-tools", "musl", "busybox", "alpine-base", "greetd" }; }
};

// The BSDs list packages alike: "name-1.2  What it is"
class Bsd : public PackageBackend {
public:
    QList<Package> ParseInstalled(QByteArray const& text) const override
    {
        auto packages = ParseList(text);
        for (auto& package : packages)
            package.isInstalled = true;
        return packages;
    }
    QList<Package> ParseFound(QByteArray const& text) const override { return ParseList(text); }

protected:
    static QList<Package> ParseList(QByteArray const& text)
    {
        static QRegularExpression const s_space(QStringLiteral("\\s"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            auto const end = line.indexOf(s_space);
            auto const [name, version] = SplitVersion(line.left(end));
            if (version.isEmpty())
                continue;
            auto summary = end < 0 ? QString() : line.mid(end).trimmed();
            bool const isInstalled = summary.startsWith(QLatin1String("(installed)")) || summary.startsWith(QLatin1String("= "));
            for (auto const* mark : { "(installed)", "= ", "< ", "> " }) {
                if (summary.startsWith(QLatin1String(mark)))
                    summary = summary.mid(int(qstrlen(mark))).trimmed();
            }
            packages << Make(name, version, summary);
            packages.last().isInstalled = isInstalled;
        }
        return packages;
    }
};

class FreeBsdPkg final : public Bsd {
public:
    QString Id() const override { return QStringLiteral("pkg"); }
    QStringList FileEndings() const override { return { ".pkg", ".txz" }; }
    QString Name() const override { return QStringLiteral("FreeBSD (pkg)"); }
    QStringList ListExplicit() const override { return { "pkg", "query", "-e", "%a = 0", "%n" }; }

    QStringList ListInstalled() const override { return { "pkg", "query", "%n\t%v\t%sb\t%c" }; }
    QList<Package> ParseInstalled(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& fields : Fields(text, 4)) {
            packages << Make(fields[0], fields[1], fields[3]);
            packages.last().size = fields[2].toLongLong();
            packages.last().isInstalled = true;
        }
        return packages;
    }
    QStringList Search(QString const& text) const override { return { "pkg", "search", "-i", "--", Escaped(text).join(QLatin1String(".*")) }; }
    QStringList ListUpdates() const override { return Simulate(Action::UpdateAll, {}); }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        static QRegularExpression const s_update(QStringLiteral("^\\s+(\\S+): (\\S+) -> (\\S+)"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            if (auto const match = s_update.match(line); match.hasMatch()) {
                packages << Make(match.captured(1), match.captured(2));
                packages.last().newVersion = match.captured(3);
                packages.last().isInstalled = true;
            }
        }
        return packages;
    }
    QStringList FindOwners(QStringList const& files) const override { return QStringList { "pkg", "which" } + files; }
    QHash<QString, QString> ParseOwners(QByteArray const& text) const override
    {
        QHash<QString, QString> owners;
        for (auto const& line : Lines(text)) {
            if (auto const at = line.indexOf(QLatin1String(" was installed by package ")); at > 0)
                owners.insert(line.left(at), SplitVersion(line.mid(at + 26).trimmed()).first);
        }
        return owners;
    }
    QStringList Describe(Package const& package) const override { return package.isInstalled ? QStringList { "pkg", "info", "-f", package.id } : QStringList { "pkg", "search", "-f", "-e", package.id }; }
    QStringList Simulate(Action action, QList<Package> const& packages) const override
    {
        auto command = Perform(action, packages);
        if (action == Action::Refresh)
            return {};
        command[2] = QStringLiteral("-n");
        return command;
    }
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override
    {
        static QRegularExpression const s_row(QStringLiteral("^\\s+(\\S+): (?:\\S+ -> )?(\\S+)"));
        QList<PackageChange> changes;
        std::optional<Kind> kind;
        for (auto const& line : Lines(text)) {
            if (line.contains(QLatin1String("INSTALLED:")) || line.contains(QLatin1String("REINSTALLED:")))
                kind = Kind::Install;
            else if (line.contains(QLatin1String("UPGRADED:")) || line.contains(QLatin1String("DOWNGRADED:")))
                kind = Kind::Upgrade;
            else if (line.contains(QLatin1String("REMOVED:")))
                kind = Kind::Remove;
            else if (auto const match = s_row.match(line); kind && match.hasMatch())
                changes << PackageChange { *kind, match.captured(1), match.captured(2) };
        }
        return changes;
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        switch (action) {
        case Action::InstallFiles:
            return QStringList { "pkg", "add" } + Ids(packages);
        case Action::Install:
            return QStringList { "pkg", "install", "-y" } + Ids(packages);
        case Action::Remove:
        case Action::RemoveOnly:
            return QStringList { "pkg", "delete", "-y" } + Ids(packages);
        case Action::UpdateAll:
            return { "pkg", "upgrade", "-y" };
        case Action::Refresh:
            return { "pkg", "update" };
        }
        return {};
    }
    QStringList Vital() const override { return { "pkg", "sudo", "greetd" }; }
};

class OpenBsdPkg final : public Bsd {
public:
    QString Id() const override { return QStringLiteral("pkg_add"); }
    QStringList FileEndings() const override { return { ".tgz" }; }
    QString Name() const override { return QStringLiteral("OpenBSD (pkg_add)"); }
    QStringList ListExplicit() const override { return { "pkg_info", "-mz" }; }
    // "name--flavor"
    QStringList ParseExplicit(QByteArray const& text) const override
    {
        auto names = Lines(text);
        for (auto& name : names)
            name = name.section(QLatin1String("--"), 0, 0);
        return names;
    }

    QStringList ListInstalled() const override { return { "pkg_info" }; }
    QStringList Search(QString const& text) const override { return { "pkg_info", "-Q", text.simplified().section(QLatin1Char(' '), 0, 0) }; }
    QStringList ListUpdates() const override { return { "pkg_add", "-u", "-n", "-x" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        // name-1.0->1.1: ok
        static QRegularExpression const s_update(QStringLiteral("([^\\s:]+)->([^\\s:]+)"));
        QList<Package> packages;
        for (auto const& line : Lines(text)) {
            auto const match = s_update.match(line);
            auto const [name, version] = SplitVersion(match.captured(1));
            if (!match.hasMatch() || version.isEmpty())
                continue;
            packages << Make(name, version);
            packages.last().newVersion = SplitVersion(match.captured(2)).second.isEmpty() ? match.captured(2) : SplitVersion(match.captured(2)).second;
            packages.last().isInstalled = true;
        }
        return packages;
    }
    QStringList Describe(Package const& package) const override { return { "pkg_info", package.id }; }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        switch (action) {
        case Action::InstallFiles:
            return QStringList { "pkg_add", "-I", "-x", "-D", "unsigned" } + Ids(packages);
        case Action::Install:
            return QStringList { "pkg_add", "-I", "-x" } + Ids(packages);
        case Action::Remove:
        case Action::RemoveOnly:
            return QStringList { "pkg_delete", "-I", "-x" } + Ids(packages);
        case Action::UpdateAll:
            return { "pkg_add", "-u", "-I", "-x" };
        case Action::Refresh:
            break;
        }
        return {};
    }
};

class Pkgin final : public Bsd {
public:
    QString Id() const override { return QStringLiteral("pkgin"); }
    QStringList FileEndings() const override { return { ".tgz" }; }
    QString Name() const override { return QStringLiteral("NetBSD (pkgin)"); }

    QStringList ListInstalled() const override { return { "pkgin", "list" }; }
    QStringList Search(QString const& text) const override { return { "pkgin", "search", Escaped(text).join(QLatin1String(".*")) }; }
    QStringList ListUpdates() const override { return { "pkgin", "-n", "upgrade" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& change : ParseSimulation(text)) {
            if (change.kind != Kind::Upgrade)
                continue;
            packages << Make(change.name, {});
            packages.last().newVersion = change.version;
            packages.last().isInstalled = true;
        }
        return packages;
    }
    QStringList Describe(Package const& package) const override { return { "pkgin", "pkg-descr", package.id }; }
    QStringList Simulate(Action action, QList<Package> const& packages) const override
    {
        auto command = Perform(action, packages);
        if (action == Action::Refresh)
            return {};
        command[1] = QStringLiteral("-n");
        return command;
    }
    QList<PackageChange> ParseSimulation(QByteArray const& text) const override
    {
        // "2 packages to install:" and then their names, over several lines
        static QRegularExpression const s_title(QStringLiteral("packages? to (?:be )?(install|upgrade|refresh|remove|delete)"));
        QList<PackageChange> changes;
        std::optional<Kind> kind;
        for (auto const& line : Lines(text)) {
            if (auto const match = s_title.match(line); match.hasMatch()) {
                auto const what = match.captured(1);
                kind = what == QLatin1String("install") ? Kind::Install : what == QLatin1String("remove") || what == QLatin1String("delete") ? Kind::Remove : Kind::Upgrade;
            } else if (kind && line.startsWith(QLatin1Char(' '))) {
                for (auto const& word : line.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                    if (auto const [name, version] = SplitVersion(word); !version.isEmpty())
                        changes << PackageChange { *kind, name, version };
                }
            } else {
                kind.reset();
            }
        }
        return changes;
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        switch (action) {
        case Action::InstallFiles:
            return QStringList { "pkg_add" } + Ids(packages);
        case Action::Install:
            return QStringList { "pkgin", "-y", "install" } + Ids(packages);
        case Action::Remove:
        case Action::RemoveOnly:
            return QStringList { "pkgin", "-y", "remove" } + Ids(packages);
        case Action::UpdateAll:
            return { "pkgin", "-y", "upgrade" };
        case Action::Refresh:
            return { "pkgin", "-y", "update" };
        }
        return {};
    }
};

class Flatpak final : public PackageBackend {
public:
    QString Id() const override { return QStringLiteral("flatpak"); }
    QStringList FileEndings() const override { return { ".flatpak", ".flatpakref" }; }
    QString Name() const override { return QStringLiteral("Flatpak"); }
    bool KnowsExplicit() const override { return true; }

    QStringList ListInstalled() const override { return { "flatpak", "list", "--app", "--columns=application:f,name:f,version:f,size:f,installation:f,description:f" }; }
    QList<Package> ParseInstalled(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& fields : Fields(text, 5)) {
            packages << Row(fields, fields.value(5));
            packages.last().size = ParseSize(fields[3]);
            packages.last().source = fields[4]; // "system" or "user"
            packages.last().isInstalled = packages.last().isProgram = packages.last().isExplicit = true;
            packages.last().icon = fields[0];
        }
        return packages;
    }
    QStringList Search(QString const& text) const override { return { "flatpak", "search", "--columns=application:f,name:f,version:f,remotes:f,description:f", "--", text }; }
    QList<Package> ParseFound(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& fields : Fields(text, 4)) {
            packages << Row(fields, fields.value(4));
            packages.last().source = fields[3].section(QLatin1Char(','), 0, 0);
            packages.last().isProgram = true;
        }
        return packages;
    }
    QStringList ListUpdates() const override { return { "flatpak", "remote-ls", "--updates", "--columns=application:f,name:f,version:f,origin:f" }; }
    QList<Package> ParseUpdates(QByteArray const& text) const override
    {
        QList<Package> packages;
        for (auto const& fields : Fields(text, 2)) {
            packages << Row(fields, {});
            packages.last().newVersion = std::exchange(packages.last().version, {});
            packages.last().source = fields.value(3);
            packages.last().isInstalled = true;
        }
        return packages;
    }
    QStringList Describe(Package const& package) const override
    {
        return package.isInstalled ? QStringList { "flatpak", "info", "--", package.id } : QStringList { "flatpak", "remote-info", "--", package.source, package.id };
    }
    QStringList Perform(Action action, QList<Package> const& packages) const override
    {
        QStringList const options { "--noninteractive", "-y" };
        switch (action) {
        case Action::InstallFiles:
            return QStringList { "flatpak", "install", "--system" } + options + QStringList { "--" } + Ids(packages);
        case Action::Install:
            return QStringList { "flatpak", "install", "--system" } + options + QStringList { "--", packages.first().source } + Ids(packages);
        case Action::Remove:
        case Action::RemoveOnly:
            return QStringList { "flatpak", "uninstall", IsOwn(packages) ? "--user" : "--system" } + options + QStringList { "--" } + Ids(packages);
        case Action::UpdateAll:
            return QStringList { "flatpak", "update", "--system" } + options;
        case Action::Refresh:
            break;
        }
        return {};
    }
    bool NeedsRoot(Action action, QList<Package> const& packages) const override { return (action != Action::Remove && action != Action::RemoveOnly) || !IsOwn(packages); }

private:
    static bool IsOwn(QList<Package> const& packages) { return !packages.isEmpty() && packages.first().source == QLatin1String("user"); }
    static Package Row(QStringList const& fields, QString const& summary)
    {
        auto package = Make(fields[0], fields.value(2), summary);
        if (!fields[1].isEmpty())
            package.title = fields[1];
        return package;
    }
};

struct Known {
    char const* id;
    char const* program;
    std::unique_ptr<PackageBackend> (*create)();
};
template<typename T>
std::unique_ptr<PackageBackend> New() { return std::make_unique<T>(); }
// One system has one of these. Others can be installed as well, so the order
// matters: Debian has a "pacman" that is a game, and Arch an "apt".
constexpr Known s_known[] = {
    { "apt", "dpkg-query", New<Apt> },
    { "dnf", "dnf", New<Dnf> },
    { "zypper", "zypper", New<Zypper> },
    { "pacman", "pacman-conf", New<Pacman> },
    { "apk", "apk", New<Apk> },
    { "pkgin", "pkgin", New<Pkgin> },
    { "pkg_add", "pkg_info", New<OpenBsdPkg> },
    { "pkg", "pkg", New<FreeBsdPkg> },
};

}

QStringList PackageBackend::ParseExplicit(QByteArray const& text) const
{
    QStringList names;
    for (auto const& line : Lines(text))
        names << line.trimmed().section(QLatin1Char(':'), 0, 0); // of "name:arch"
    return names;
}

std::unique_ptr<PackageBackend> PackageBackend::Create(QString const& id)
{
    for (auto const& known : s_known) {
        if (id == QLatin1String(known.id))
            return known.create();
    }
    return id == QLatin1String("flatpak") ? New<Flatpak>() : id == QLatin1String("aur") ? New<Aur>() : nullptr;
}

std::vector<std::unique_ptr<PackageBackend>> PackageBackend::Available()
{
    std::vector<std::unique_ptr<PackageBackend>> backends;
    // The database of the one that the system uses exists.
    static constexpr std::pair<char const*, char const*> s_databases[] = {
        { "pacman", "/var/lib/pacman/local" }, { "apt", "/var/lib/dpkg/status" }, { "dnf", "/etc/dnf" }, { "zypper", "/etc/zypp" }, { "apk", "/lib/apk/db" }, { "apk", "/usr/lib/apk/db" }, { "pkgin", "/var/db/pkgin" }, { "pkgin", "/usr/pkg/etc/pkgin" }, { "pkg", "/var/db/pkg/local.sqlite" }, { "pkg_add", "/var/db/pkg" }
    };
    auto const forced = qEnvironmentVariable("VITRE_TEST_PACKAGE_MANAGER");
    for (auto const& known : s_known) {
        bool const isUsed = forced.isEmpty() ? std::any_of(std::begin(s_databases), std::end(s_databases), [&](auto const& database) { return qstrcmp(database.first, known.id) == 0 && QFileInfo::exists(QLatin1String(database.second)); }) : forced == QLatin1String(known.id);
        if (isUsed && Exists(known.program)) {
            backends.push_back(known.create());
            break;
        }
    }
    // Only on Arch Linux and what is made of it, and not for root, who can't build any.
    if (!backends.empty() && backends.front()->Id() == QLatin1String("pacman") && Exists("curl") && ::getuid() != 0 && (forced.isEmpty() || qEnvironmentVariableIsSet("VITRE_TEST_AUR")) && !QFileInfo::exists(QStringLiteral("/etc/artix-release")))
        backends.push_back(New<Aur>());
    if (Exists("flatpak") && (forced.isEmpty() || qEnvironmentVariableIsSet("VITRE_TEST_FLATPAK")))
        backends.push_back(New<Flatpak>());
    return backends;
}

}

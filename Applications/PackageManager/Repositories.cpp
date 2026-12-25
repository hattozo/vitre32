// SPDX-License-Identifier: BSD-2-Clause
#include "Repositories.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Repositories", text); }

static RepositoryChange Failed(QString const& error)
{
    RepositoryChange change;
    change.error = error;
    return change;
}

static QString ReadText(QString const& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

// These go into files of the system, where a line break or a bracket could mean
// anything.
static bool IsName(QString const& name)
{
    static QRegularExpression const s_name(QStringLiteral("^[A-Za-z0-9@_][A-Za-z0-9@._+-]{0,99}$"));
    return s_name.match(name).hasMatch();
}

static bool IsAddress(QString const& address)
{
    static QRegularExpression const s_address(QStringLiteral("^(https?|ftp|file)://[^\\s\"'\\\\<>`]{1,500}$"));
    return s_address.match(address).hasMatch();
}

static QString BadName() { return Tr("The name may only have letters, digits and the characters . _ + - @."); }
static QString BadAddress() { return Tr("This is no address. It has to begin with https:// or the like, and may not have spaces."); }

QStringList RepositoryChange::Describe() const
{
    QStringList text;
    for (auto const& file : files) {
        text << file.path + QLatin1Char(':');
        auto before = file.before.split(QLatin1Char('\n'));
        auto after = file.after.split(QLatin1Char('\n'));
        // Changes are always in one place.
        while (!before.isEmpty() && !after.isEmpty() && before.first() == after.first()) {
            before.removeFirst();
            after.removeFirst();
        }
        while (!before.isEmpty() && !after.isEmpty() && before.last() == after.last()) {
            before.removeLast();
            after.removeLast();
        }
        for (auto const& line : before) {
            if (!line.trimmed().isEmpty())
                text << QStringLiteral("-  ") + line;
        }
        for (auto const& line : after) {
            if (!line.trimmed().isEmpty())
                text << QStringLiteral("+  ") + line;
        }
    }
    if (!command.isEmpty())
        text << command.join(QLatin1Char(' '));
    return text;
}

namespace {

// [name] and what follows, in pacman.conf and the files that it includes.
class PacmanList final : public RepositoryList {
public:
    explicit PacmanList(QString root)
        : m_root(std::move(root))
    {
    }

    QList<Repository> Read() const override
    {
        QList<Repository> all;
        QSet<QString> seen;
        ReadFile(QStringLiteral("/etc/pacman.conf"), all, seen);
        return all;
    }

    RepositoryChange Switch(Repository const& repository, bool on) const override
    {
        return Edit(repository, [on](QStringList& lines, int first, int count) {
            for (int i = first; i < first + count; ++i) {
                auto& line = lines[i];
                if (!on)
                    line.prepend(QLatin1Char('#'));
                else if (line.startsWith(QLatin1Char('#')))
                    line.remove(0, line.startsWith(QLatin1String("# ")) ? 2 : 1);
            }
        });
    }

    RepositoryChange Remove(Repository const& repository) const override
    {
        return Edit(repository, [](QStringList& lines, int first, int count) {
            lines.remove(first, count);
            if (first > 0 && first < lines.size() && lines[first].trimmed().isEmpty() && lines[first - 1].trimmed().isEmpty())
                lines.removeAt(first);
        });
    }

    RepositoryChange Add(NewRepository const& wanted) const override
    {
        if (!IsName(wanted.name) || wanted.name == QLatin1String("options"))
            return Failed(BadName());
        if (!IsAddress(wanted.address))
            return Failed(BadAddress());
        for (auto const& other : Read()) {
            if (other.name == wanted.name)
                return Failed(Tr("There is a repository with this name already."));
        }
        static QRegularExpression const s_key(QStringLiteral("^(0x)?([0-9A-Fa-f]{16}|[0-9A-Fa-f]{40})$"));
        auto const key = QString(wanted.more).remove(QLatin1Char(' '));
        if (!key.isEmpty() && !s_key.match(key).hasMatch())
            return Failed(Tr("The key has to be its number, with 16 or 40 digits and letters from A to F."));
        auto const path = QStringLiteral("/etc/pacman.conf");
        auto const before = ReadText(m_root + path);
        if (before.isEmpty())
            return Failed(Tr("%1 can't be read.").arg(path));
        // At the end: the first one that has a package wins, and that should be
        // the distribution.
        auto after = before;
        while (after.endsWith(QLatin1String("\n\n")))
            after.chop(1);
        if (!after.endsWith(QLatin1Char('\n')))
            after += QLatin1Char('\n');
        after += QStringLiteral("\n[%1]\n").arg(wanted.name);
        if (wanted.allowUnsigned)
            after += QStringLiteral("SigLevel = Optional TrustAll\n");
        after += QStringLiteral("Server = %1\n").arg(wanted.address);
        RepositoryChange change;
        change.files.append({ path, before, after });
        if (!key.isEmpty())
            change.command = { QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("pacman-key --recv-keys %1 && pacman-key --lsign-key %1").arg(key) };
        return change;
    }

    QString AddressHint() const override { return QStringLiteral("https://example.org/$repo/os/$arch"); }
    QString MoreLabel() const override { return Tr("Signing &key (if it has one):"); }
    bool CanAllowUnsigned() const override { return true; }
    // Its database is not renewed alone, as that leads to partial upgrades.
    QString NoteAfterwards() const override { return Tr("Its packages appear after the next \"Update All\"."); }

private:
    struct Block {
        QString name;
        QString address;
        int first;
        int count;
        bool isOn;
    };

    static std::optional<QString> Title(QString line, bool& isOn)
    {
        static QRegularExpression const s_title(QStringLiteral("^(#?)\\s?\\[([^\\]\\s]+)\\]\\s*$"));
        auto const match = s_title.match(line);
        if (!match.hasMatch())
            return {};
        isOn = match.captured(1).isEmpty();
        return match.captured(2);
    }

    // Whether an included file has repositories of its own, and not only
    // addresses.
    bool IsConfiguration(QString const& path) const
    {
        bool isOn = false;
        for (auto const& line : ReadText(m_root + path).split(QLatin1Char('\n'))) {
            if (Title(line, isOn) && isOn)
                return true;
        }
        return false;
    }

    static QString ValueOf(QString line, char const* key)
    {
        line = line.trimmed();
        while (line.startsWith(QLatin1Char('#')))
            line = line.mid(1).trimmed();
        auto const equals = line.indexOf(QLatin1Char('='));
        return equals > 0 && line.left(equals).trimmed() == QLatin1String(key) ? line.mid(equals + 1).trimmed() : QString();
    }

    QList<Block> Blocks(QStringList const& lines) const
    {
        QList<Block> blocks;
        for (int i = 0; i < lines.size(); ++i) {
            bool isOn = false;
            auto const title = Title(lines[i], isOn);
            if (!title || *title == QLatin1String("options"))
                continue;
            Block block { *title, {}, i, 1, isOn };
            for (int next = i + 1; next < lines.size(); ++next) {
                auto const& line = lines[next];
                bool ignored = false;
                auto const include = ValueOf(line, "Include");
                // One that is off ends where the comments do.
                if (line.trimmed().isEmpty() || Title(line, ignored) || line.trimmed().startsWith(QLatin1Char('#')) == isOn)
                    break;
                if (!include.isEmpty() && IsConfiguration(include))
                    break;
                bool const isSetting = !include.isEmpty() || !ValueOf(line, "Server").isEmpty() || !ValueOf(line, "CacheServer").isEmpty() || !ValueOf(line, "SigLevel").isEmpty() || !ValueOf(line, "Usage").isEmpty();
                if (!isSetting)
                    break;
                if (block.address.isEmpty())
                    block.address = include.isEmpty() ? ValueOf(line, "Server") : include;
                ++block.count;
            }
            // Some comments only look like it, and one is an example.
            if (!isOn && (block.address.isEmpty() || block.address.startsWith(QLatin1String("file:"))))
                continue;
            blocks << block;
        }
        return blocks;
    }

    void ReadFile(QString const& path, QList<Repository>& all, QSet<QString>& seen) const
    {
        if (seen.contains(path) || seen.size() > 50)
            return;
        seen.insert(path);
        auto const lines = ReadText(m_root + path).split(QLatin1Char('\n'));
        for (auto const& block : Blocks(lines)) {
            Repository repository;
            repository.manager = QStringLiteral("pacman");
            repository.name = block.name;
            repository.address = block.address;
            repository.isOn = block.isOn;
            repository.isVital = block.name == QLatin1String("core") || block.name == QLatin1String("extra");
            repository.file = path;
            repository.position = block.first;
            all << repository;
        }
        for (auto const& line : lines) {
            if (auto const include = ValueOf(line, "Include"); !line.trimmed().startsWith(QLatin1Char('#')) && !include.isEmpty() && IsConfiguration(include))
                ReadFile(include, all, seen);
        }
    }

    template<typename Function>
    RepositoryChange Edit(Repository const& repository, Function const& edit) const
    {
        auto const before = ReadText(m_root + repository.file);
        auto lines = before.split(QLatin1Char('\n'));
        for (auto const& block : Blocks(lines)) {
            if (block.name != repository.name || block.first != repository.position)
                continue;
            edit(lines, block.first, block.count);
            RepositoryChange change;
            change.files.append({ repository.file, before, lines.join(QLatin1Char('\n')) });
            return change;
        }
        return Failed(Tr("%1 has changed in the meantime.").arg(repository.file));
    }

    QString m_root;
};

// The files of dnf and zypper: [id] with "enabled=1"
class RpmList final : public RepositoryList {
public:
    RpmList(QString manager, QString root)
        : m_manager(std::move(manager))
        , m_root(std::move(root))
        , m_directory(m_manager == QLatin1String("dnf") ? QStringLiteral("/etc/yum.repos.d/") : QStringLiteral("/etc/zypp/repos.d/"))
    {
    }

    QList<Repository> Read() const override
    {
        QList<Repository> all;
        for (auto const& name : QDir(m_root + m_directory).entryList({ QStringLiteral("*.repo") }, QDir::Files, QDir::Name)) {
            auto const lines = ReadText(m_root + m_directory + name).split(QLatin1Char('\n'));
            for (int i = 0; i < lines.size(); ++i) {
                auto const id = Section(lines[i]);
                if (id.isEmpty())
                    continue;
                Repository repository;
                repository.manager = m_manager;
                repository.name = id;
                repository.file = m_directory + name;
                repository.position = i;
                static QStringList const s_main { "fedora", "updates", "repo-oss", "repo-update", "openSUSE:repo-oss", "openSUSE:repo-update" };
                repository.isVital = s_main.contains(id);
                for (int next = i + 1; next < lines.size() && Section(lines[next]).isEmpty(); ++next) {
                    auto const key = lines[next].section(QLatin1Char('='), 0, 0).trimmed();
                    auto const value = lines[next].section(QLatin1Char('='), 1).trimmed();
                    if (key == QLatin1String("name"))
                        repository.title = value;
                    else if (key == QLatin1String("enabled"))
                        repository.isOn = value != QLatin1String("0") && value.compare(QLatin1String("false"), Qt::CaseInsensitive) != 0;
                    else if (key == QLatin1String("baseurl") || ((key == QLatin1String("metalink") || key == QLatin1String("mirrorlist")) && repository.address.isEmpty()))
                        repository.address = value;
                }
                all << repository;
            }
        }
        return all;
    }

    RepositoryChange Switch(Repository const& repository, bool on) const override
    {
        return Edit(repository, [on](QStringList& lines, int first, int end) {
            auto const wanted = QStringLiteral("enabled=%1").arg(int(on));
            for (int i = first + 1; i < end; ++i) {
                if (lines[i].section(QLatin1Char('='), 0, 0).trimmed() == QLatin1String("enabled")) {
                    lines[i] = wanted;
                    return;
                }
            }
            lines.insert(first + 1, wanted);
        });
    }

    RepositoryChange Remove(Repository const& repository) const override
    {
        return Edit(repository, [](QStringList& lines, int first, int end) { lines.remove(first, end - first); });
    }

    RepositoryChange Add(NewRepository const& wanted) const override
    {
        if (!IsName(wanted.name))
            return Failed(BadName());
        if (!IsAddress(wanted.address) || (!wanted.more.isEmpty() && !IsAddress(wanted.more)))
            return Failed(BadAddress());
        for (auto const& other : Read()) {
            if (other.name == wanted.name)
                return Failed(Tr("There is a repository with this name already."));
        }
        auto const path = m_directory + wanted.name + QStringLiteral(".repo");
        if (QFile::exists(m_root + path))
            return Failed(Tr("There is a repository with this name already."));
        RepositoryChange change;
        auto text = QStringLiteral("[%1]\nname=%1\nbaseurl=%2\nenabled=1\ngpgcheck=%3\n").arg(wanted.name, wanted.address).arg(int(!wanted.allowUnsigned));
        if (!wanted.more.isEmpty())
            text += QStringLiteral("gpgkey=%1\n").arg(wanted.more);
        change.files.append({ path, {}, text });
        return change;
    }

    QString AddressHint() const override { return m_manager == QLatin1String("dnf") ? QStringLiteral("https://example.org/fedora/$releasever/$basearch/") : QStringLiteral("https://example.org/opensuse/"); }
    QString MoreLabel() const override { return Tr("Address of the signing &key:"); }
    bool CanAllowUnsigned() const override { return true; }

private:
    static QString Section(QString const& line)
    {
        auto const text = line.trimmed();
        return text.startsWith(QLatin1Char('[')) && text.endsWith(QLatin1Char(']')) ? text.mid(1, text.size() - 2) : QString();
    }

    template<typename Function>
    RepositoryChange Edit(Repository const& repository, Function const& edit) const
    {
        auto const before = ReadText(m_root + repository.file);
        auto lines = before.split(QLatin1Char('\n'));
        if (repository.position >= lines.size() || Section(lines[repository.position]) != repository.name)
            return Failed(Tr("%1 has changed in the meantime.").arg(repository.file));
        int end = repository.position + 1;
        while (end < lines.size() && Section(lines[end]).isEmpty())
            ++end;
        if (end == lines.size() && lines.last().isEmpty())
            --end; // the end of the last line
        edit(lines, repository.position, end);
        auto const after = lines.join(QLatin1Char('\n'));
        RepositoryChange change;
        change.files.append({ repository.file, before, after.trimmed().isEmpty() ? QString() : after });
        return change;
    }

    QString m_manager;
    QString m_root;
    QString m_directory;
};

// One in each line, and off with a "#" before it: of apt, apk and pkgin. Newer
// files of apt have paragraphs instead ("deb822").
class LineList final : public RepositoryList {
public:
    LineList(QString manager, QString root)
        : m_manager(std::move(manager))
        , m_root(std::move(root))
        , m_isApt(m_manager == QLatin1String("apt"))
    {
    }

    QList<Repository> Read() const override
    {
        QList<Repository> all;
        for (auto const& path : Files()) {
            auto const lines = ReadText(m_root + path).split(QLatin1Char('\n'));
            if (path.endsWith(QLatin1String(".sources"))) {
                ReadParagraphs(path, lines, all);
                continue;
            }
            for (int i = 0; i < lines.size(); ++i) {
                bool isOn = true;
                auto const text = Entry(lines[i], isOn);
                if (text.isEmpty())
                    continue;
                Repository repository;
                repository.manager = m_manager;
                repository.file = path;
                repository.position = i;
                repository.isOn = isOn;
                // "deb [arch=amd64] https://... stable main", or only the address
                static QRegularExpression const s_options(QStringLiteral("\\s*\\[[^\\]]*\\]"));
                auto const words = QString(text).remove(s_options).split(QLatin1Char(' '), Qt::SkipEmptyParts);
                repository.address = m_isApt ? words.value(1) : words.last();
                repository.name = m_isApt ? (words.mid(2) + (words.first() == QLatin1String("deb-src") ? QStringList { "(source code)" } : QStringList())).join(QLatin1Char(' ')) : NameFrom(repository.address);
                if (!isOn && repository.address.startsWith(QLatin1String("cdrom:")))
                    continue; // that of the installation
                repository.isVital = i == FirstOn(lines) && path == Files().first() && isOn;
                all << repository;
            }
        }
        return all;
    }

    RepositoryChange Switch(Repository const& repository, bool on) const override
    {
        auto const before = ReadText(m_root + repository.file);
        auto lines = before.split(QLatin1Char('\n'));
        if (repository.position >= lines.size())
            return Changed(repository);
        if (repository.file.endsWith(QLatin1String(".sources"))) {
            int const end = EndOfParagraph(lines, repository.position);
            auto const wanted = QStringLiteral("Enabled: %1").arg(on ? QStringLiteral("yes") : QStringLiteral("no"));
            int at = repository.position;
            while (at < end && !lines[at].startsWith(QLatin1String("Enabled:"), Qt::CaseInsensitive))
                ++at;
            if (at < end)
                lines[at] = wanted;
            else
                lines.insert(repository.position, wanted);
            return Write(repository, before, lines);
        }
        bool isOn = false;
        auto& line = lines[repository.position];
        if (Entry(line, isOn).isEmpty() || isOn == on)
            return Changed(repository);
        if (on)
            line = Entry(line, isOn);
        else
            line.prepend(QLatin1String("# "));
        return Write(repository, before, lines);
    }

    RepositoryChange Remove(Repository const& repository) const override
    {
        auto const before = ReadText(m_root + repository.file);
        auto lines = before.split(QLatin1Char('\n'));
        if (repository.position >= lines.size())
            return Changed(repository);
        bool const isParagraph = repository.file.endsWith(QLatin1String(".sources"));
        lines.remove(repository.position, isParagraph ? EndOfParagraph(lines, repository.position) - repository.position : 1);
        return Write(repository, before, lines);
    }

    RepositoryChange Add(NewRepository const& wanted) const override
    {
        RepositoryChange change;
        if (!m_isApt) {
            if (!IsAddress(wanted.address))
                return Failed(BadAddress());
            auto const path = Files().first();
            auto const before = ReadText(m_root + path);
            auto after = before;
            if (!after.isEmpty() && !after.endsWith(QLatin1Char('\n')))
                after += QLatin1Char('\n');
            change.files.append({ path, before, after + wanted.address + QLatin1Char('\n') });
            return change;
        }
        if (!IsName(wanted.name))
            return Failed(BadName());
        // Everyone who has a repository tells the line for it.
        static QRegularExpression const s_line(QStringLiteral("^deb(-src)?(\\s+\\[[A-Za-z0-9=,._/ +:-]*\\])?\\s+(https?|ftp|file)://[^\\s\\[\\]#]+\\s+[A-Za-z0-9._/-]+(\\s+[A-Za-z0-9._/-]+)*$"));
        auto const line = wanted.address.trimmed();
        bool const isOneLine = std::none_of(line.begin(), line.end(), [](QChar c) { return c != QLatin1Char(' ') && (c.isSpace() || !c.isPrint()); });
        if (!isOneLine || !s_line.match(line).hasMatch())
            return Failed(Tr("This is no line for apt. It looks like \"deb https://example.org/debian stable main\"."));
        auto const path = QStringLiteral("/etc/apt/sources.list.d/%1.list").arg(wanted.name);
        if (QFile::exists(m_root + path))
            return Failed(Tr("There is a repository with this name already."));
        change.files.append({ path, {}, line + QLatin1Char('\n') });
        return change;
    }

    QString AddressHint() const override { return m_isApt ? QStringLiteral("deb https://example.org/debian stable main") : QStringLiteral("https://example.org/packages"); }
    bool NeedsName() const override { return m_isApt; }
    QString NoteAfterwards() const override { return Tr("Its packages appear after \"Check for Updates\"."); }

private:
    QStringList Files() const
    {
        if (!m_isApt)
            return { m_manager == QLatin1String("apk") ? QStringLiteral("/etc/apk/repositories") : QStringLiteral("/usr/pkg/etc/pkgin/repositories.conf") };
        QStringList files { QStringLiteral("/etc/apt/sources.list") };
        for (auto const& name : QDir(m_root + QStringLiteral("/etc/apt/sources.list.d")).entryList({ QStringLiteral("*.list"), QStringLiteral("*.sources") }, QDir::Files, QDir::Name))
            files << QStringLiteral("/etc/apt/sources.list.d/") + name;
        return files;
    }

    // The line without its "#". Empty if it is anything else.
    QString Entry(QString line, bool& isOn) const
    {
        line = line.trimmed();
        isOn = !line.startsWith(QLatin1Char('#'));
        while (line.startsWith(QLatin1Char('#')))
            line = line.mid(1).trimmed();
        static QRegularExpression const s_apt(QStringLiteral("^deb(-src)?\\s+(\\[[^\\]]*\\]\\s+)?\\S+:\\S*\\s+\\S+"));
        static QRegularExpression const s_other(QStringLiteral("^(@\\S+\\s+)?(https?|ftp|file)://\\S+$|^/\\S+$"));
        return (m_isApt ? s_apt : s_other).match(line).hasMatch() ? line : QString();
    }

    int FirstOn(QStringList const& lines) const
    {
        for (int i = 0; i < lines.size(); ++i) {
            bool isOn = false;
            if (!Entry(lines[i], isOn).isEmpty() && isOn)
                return i;
        }
        return -1;
    }

    static QString NameFrom(QString const& address)
    {
        auto const parts = address.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        return parts.mid(std::max(qsizetype(0), parts.size() - 2)).join(QLatin1Char('/'));
    }

    static int EndOfParagraph(QStringList const& lines, int from)
    {
        while (from < lines.size() && !lines[from].trimmed().isEmpty())
            ++from;
        return from;
    }

    void ReadParagraphs(QString const& path, QStringList const& lines, QList<Repository>& all) const
    {
        for (int i = 0; i < lines.size(); ++i) {
            if (lines[i].trimmed().isEmpty())
                continue;
            int const end = EndOfParagraph(lines, i);
            Repository repository;
            repository.manager = m_manager;
            repository.file = path;
            repository.position = i;
            QString suites;
            QString components;
            for (int at = i; at < end; ++at) {
                auto const key = lines[at].section(QLatin1Char(':'), 0, 0).trimmed().toLower();
                auto const value = lines[at].section(QLatin1Char(':'), 1).trimmed();
                if (key == QLatin1String("uris"))
                    repository.address = value;
                else if (key == QLatin1String("suites"))
                    suites = value;
                else if (key == QLatin1String("components"))
                    components = value;
                else if (key == QLatin1String("enabled"))
                    repository.isOn = value.compare(QLatin1String("no"), Qt::CaseInsensitive) != 0;
            }
            repository.name = (suites + QLatin1Char(' ') + components).trimmed();
            // That of the distribution, whatever its name
            repository.isVital = path.endsWith(QLatin1String("/debian.sources")) || path.endsWith(QLatin1String("/ubuntu.sources"));
            if (!repository.address.isEmpty())
                all << repository;
            i = end;
        }
    }

    static RepositoryChange Changed(Repository const& repository) { return Failed(Tr("%1 has changed in the meantime.").arg(repository.file)); }

    static RepositoryChange Write(Repository const& repository, QString const& before, QStringList const& lines)
    {
        auto const after = lines.join(QLatin1Char('\n'));
        RepositoryChange change;
        change.files.append({ repository.file, before, after.trimmed().isEmpty() ? QString() : after });
        return change;
    }

    QString m_manager;
    QString m_root;
    bool m_isApt;
};

class FlatpakList final : public RepositoryList {
public:
    QList<Repository> Read() const override
    {
        QProcess process;
        process.start(QStringLiteral("flatpak"), { "remotes", "--show-disabled", "--columns=name:f,title:f,url:f,options:f" });
        if (!process.waitForFinished(10000))
            return {};
        QList<Repository> all;
        for (auto const& line : QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            auto const fields = line.split(QLatin1Char('\t'));
            if (fields.size() < 3)
                continue;
            auto const options = fields.value(3).split(QLatin1Char(','));
            Repository repository;
            repository.manager = QStringLiteral("flatpak");
            repository.name = fields[0];
            repository.title = fields[1] == QLatin1String("-") ? QString() : fields[1];
            repository.address = fields[2];
            repository.isOn = !options.contains(QLatin1String("disabled"));
            repository.isOwn = options.contains(QLatin1String("user"));
            all << repository;
        }
        return all;
    }
    RepositoryChange Switch(Repository const& repository, bool on) const override
    {
        return Run(repository.isOwn, { "remote-modify", on ? "--enable" : "--disable" }, { repository.name });
    }
    RepositoryChange Remove(Repository const& repository) const override { return Run(repository.isOwn, { "remote-delete" }, { repository.name }); }
    RepositoryChange Add(NewRepository const& wanted) const override
    {
        if (!IsName(wanted.name))
            return Failed(BadName());
        if (!IsAddress(wanted.address))
            return Failed(BadAddress());
        return Run(false, { "remote-add", "--if-not-exists" }, { wanted.name, wanted.address });
    }
    QString AddressHint() const override { return QStringLiteral("https://dl.flathub.org/repo/flathub.flatpakrepo"); }

private:
    static RepositoryChange Run(bool isOwn, QStringList const& options, QStringList const& arguments)
    {
        RepositoryChange change;
        change.command = QStringList { "flatpak" } + options + QStringList { isOwn ? "--user" : "--system", "--" } + arguments;
        change.needsRoot = !isOwn;
        return change;
    }
};

}

std::unique_ptr<RepositoryList> RepositoryList::For(QString const& manager, QString const& root)
{
    if (manager == QLatin1String("pacman"))
        return std::make_unique<PacmanList>(root);
    if (manager == QLatin1String("dnf") || manager == QLatin1String("zypper"))
        return std::make_unique<RpmList>(manager, root);
    if (manager == QLatin1String("apt") || manager == QLatin1String("apk") || manager == QLatin1String("pkgin"))
        return std::make_unique<LineList>(manager, root);
    if (manager == QLatin1String("flatpak"))
        return std::make_unique<FlatpakList>();
    return nullptr; // FreeBSD's files are a language of their own, and OpenBSD has only one address
}

}

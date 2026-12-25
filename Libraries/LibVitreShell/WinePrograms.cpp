// SPDX-License-Identifier: BSD-2-Clause
#include "WinePrograms.h"

#include "Launcher.h"
#include "MissingParts.h"
#include "ProgramFile.h"

#include <LibVitreCore/WinePrefixes.h>
#include <LibVitreImport/Shortcut.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QMessageBox>

#include <algorithm>

namespace Vitre {

static QString FromPath(std::filesystem::path const& path) { return QString::fromStdString(path.string()); }

// One name in a directory, whose case may differ. Empty if there is none.
static QString FindIn(QString const& directory, QString const& name)
{
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        return {};
    auto const exact = directory + QLatin1Char('/') + name;
    if (QFileInfo::exists(exact))
        return exact;
    for (auto const& other : QDir(directory).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (other.compare(name, Qt::CaseInsensitive) == 0)
            return directory + QLatin1Char('/') + other;
    }
    return {};
}

// "C:\Program Files\..." in the file system. Empty if it does not exist.
static QString ToUnixPath(QString const& prefix, QString const& path)
{
    if (path.size() < 3 || path[1] != QLatin1Char(':'))
        return {};
    auto result = FindIn(prefix + QStringLiteral("/dosdevices"), path.left(2).toLower());
    for (auto const& part : path.mid(3).split(QLatin1Char('\\'), Qt::SkipEmptyParts)) {
        if (result.isEmpty())
            break;
        result = FindIn(result, part);
    }
    return result;
}

// For everyone, and those of each user.
static QStringList RootsOf(QString const& prefix)
{
    static QString const s_below = QStringLiteral("Microsoft/Windows/Start Menu/Programs");
    auto const drive = prefix + QStringLiteral("/drive_c/");
    QStringList roots;
    for (auto const& user : QDir(drive + QStringLiteral("users")).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        roots << drive + QStringLiteral("users/") + user + QStringLiteral("/AppData/Roaming/") + s_below;
    roots << drive + QStringLiteral("ProgramData/") + s_below;
    roots.removeIf([](QString const& root) { return !QFileInfo(root).isDir(); });
    return roots;
}

QStringList WineProgramDirs()
{
    QStringList directories;
    for (auto const& prefix : WinePrefixes()) {
        for (auto const& root : RootsOf(FromPath(prefix))) {
            directories << root;
            QDirIterator below(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (below.hasNext() && directories.size() < 500)
                directories << below.next();
        }
    }
    return directories;
}

QList<WineProgram> WinePrograms()
{
    QList<WineProgram> programs;
    for (auto const& path : WinePrefixes()) {
        auto const prefix = FromPath(path);
        for (auto const& root : RootsOf(prefix)) {
            QDirIterator links(root, { QStringLiteral("*.lnk") }, QDir::Files, QDirIterator::Subdirectories);
            while (links.hasNext() && programs.size() < 2000) {
                links.next();
                WineProgram program;
                program.prefix = prefix;
                program.link = links.filePath();
                program.name = links.fileInfo().completeBaseName();
                program.folders = QDir(root).relativeFilePath(links.fileInfo().path()).split(QLatin1Char('/'));
                program.folders.removeAll(QStringLiteral("."));
                // Some programs are there for everyone and for the user.
                if (std::any_of(programs.begin(), programs.end(), [&](auto const& other) { return other.name == program.name && other.folders == program.folders && other.prefix == prefix; }))
                    continue;
                QFile file(program.link);
                if (file.size() < 1 << 20 && file.open(QIODevice::ReadOnly)) {
                    auto const data = file.readAll();
                    try {
                        auto const shortcut = Import::ReadShortcut(Import::Bytes(std::span(reinterpret_cast<std::uint8_t const*>(data.constData()), std::size_t(data.size()))));
                        program.description = QString::fromStdString(shortcut.description);
                        program.target = ToUnixPath(prefix, QString::fromStdString(shortcut.target));
                        program.icon = ToUnixPath(prefix, QString::fromStdString(shortcut.icon));
                    } catch (Import::Error const&) {
                        // Wine may still understand it.
                    }
                }
                programs << program;
            }
        }
    }
    std::sort(programs.begin(), programs.end(), [](auto const& a, auto const& b) {
        if (a.folders.isEmpty() != b.folders.isEmpty())
            return b.folders.isEmpty();
        auto const order = a.folders.join(QLatin1Char('/')).compare(b.folders.join(QLatin1Char('/')), Qt::CaseInsensitive);
        return order ? order < 0 : a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return programs;
}

QIcon WineProgram::Icon() const
{
    // Reading them from the programs takes a moment, and the menu does it often.
    static QHash<QString, QIcon> s_icons;
    for (auto const& path : { icon, target }) {
        if (path.isEmpty())
            continue;
        QFileInfo const file(path);
        auto const key = path + QString::number(file.lastModified().toMSecsSinceEpoch());
        auto found = s_icons.constFind(key);
        if (found == s_icons.constEnd())
            found = s_icons.insert(key, file.suffix().compare(QLatin1String("ico"), Qt::CaseInsensitive) == 0 ? QIcon(path) : ReadProgramIcon(file));
        if (!found->isNull())
            return *found;
    }
    return target.isEmpty() ? Launcher::IconFor(nullptr) : Launcher::IconForFile(QFileInfo(target));
}

void WineProgram::Start() const
{
    if (!MissingParts::Require(QStringLiteral("wine")))
        return;
    if (!Launcher::Run({ QStringLiteral("env"), QStringLiteral("WINEPREFIX=") + prefix, QStringLiteral("wine"), QStringLiteral("start"), QStringLiteral("/unix"), link }))
        QMessageBox::warning(nullptr, name, QObject::tr("%1 could not be started.").arg(name));
}

}

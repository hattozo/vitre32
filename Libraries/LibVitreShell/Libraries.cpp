// SPDX-License-Identifier: BSD-2-Clause
#include "Libraries.h"

#include "Places.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>

namespace Vitre {

static constexpr char const* s_kinds[] = { "General", "Documents", "Music", "Pictures", "Videos" };

static std::filesystem::path LibrariesFile() { return XdgPaths::SettingsFile().parent_path() / "Libraries.ini"; }

static std::string Joined(QStringList folders)
{
    for (auto& folder : folders)
        folder.replace(QLatin1Char('%'), QLatin1String("%25")).replace(QLatin1Char(','), QLatin1String("%2C"));
    return folders.join(QLatin1Char(',')).toStdString();
}
static QStringList Separated(std::string const& text)
{
    auto folders = QString::fromStdString(text).split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (auto& folder : folders)
        folder.replace(QLatin1String("%2C"), QLatin1String(",")).replace(QLatin1String("%25"), QLatin1String("%"));
    return folders;
}

QStringList Library::Existing() const
{
    QStringList there;
    for (auto const& folder : folders) {
        if (QFileInfo(folder).isDir())
            there << folder;
    }
    return there;
}

QString Library::SaveFolder() const
{
    auto const there = Existing();
    return there.contains(save) ? save : there.value(0);
}

QIcon Library::Icon() const
{
    auto const usual = QIcon::fromTheme(QStringLiteral("vitre32-library"), QIcon::fromTheme(QStringLiteral("folder")));
    if (kind == Kind::General)
        return usual;
    return QIcon::fromTheme(QStringLiteral("vitre32-library-") + QString::fromLatin1(s_kinds[int(kind)]).toLower(), usual);
}

QList<Library> Library::Usual()
{
    QList<Library> libraries;
    for (auto const& [place, kind] : { std::pair { QStandardPaths::DocumentsLocation, Kind::Documents }, { QStandardPaths::MusicLocation, Kind::Music }, { QStandardPaths::PicturesLocation, Kind::Pictures }, { QStandardPaths::MoviesLocation, Kind::Videos } }) {
        auto const path = QStandardPaths::writableLocation(place);
        // Without such a folder, the place is the home directory.
        if (QDir(path).exists() && path != QDir::homePath())
            libraries << Library { QString::fromLatin1(s_kinds[int(kind)]), NameOfPlace(path), { path }, path, kind, true };
    }
    return libraries;
}

QList<Library> Library::All()
{
    auto const file = ConfigFile::Load(LibrariesFile());
    if (!file || !file->Get("Libraries", "Keys"))
        return Usual();
    QList<Library> libraries;
    for (auto const& key : Separated(file->Get("Libraries", "Keys").value_or(""))) {
        auto const section = "Library " + key.toStdString();
        auto const name = file->Get(section, "Name");
        if (!name)
            continue;
        Library library { key, QString::fromStdString(*name), Separated(file->Get(section, "Folders").value_or("")), QString::fromStdString(file->Get(section, "Save").value_or("")) };
        for (int i = 0; i < int(std::size(s_kinds)); ++i) {
            if (file->Get(section, "Kind").value_or("") == s_kinds[i])
                library.kind = Kind(i);
        }
        library.isShown = file->GetBool(section, "Shown").value_or(true);
        libraries << library;
    }
    std::ranges::stable_sort(libraries, [](auto const& a, auto const& b) { return a.name.localeAwareCompare(b.name) < 0; });
    return libraries;
}

bool Library::SaveAll(QList<Library> const& libraries)
{
    ConfigFile file;
    QStringList keys;
    for (auto const& library : libraries) {
        keys << library.key;
        auto const section = "Library " + library.key.toStdString();
        file.Set(section, "Name", library.name.toStdString());
        file.Set(section, "Folders", Joined(library.folders));
        file.Set(section, "Save", library.save.toStdString());
        file.Set(section, "Kind", s_kinds[int(library.kind)]);
        file.Set(section, "Shown", library.isShown ? "true" : "false");
    }
    file.Set("Libraries", "Keys", Joined(keys));
    return file.Save(LibrariesFile());
}

std::optional<Library> Library::Find(QString const& key)
{
    for (auto const& library : All()) {
        if (library.key == key)
            return library;
    }
    return {};
}

std::optional<Library> Library::FindPage(QString const& page) { return page.startsWith(QLatin1String("Library-")) ? Find(page.mid(8)) : std::nullopt; }

bool Library::Save(Library const& changed)
{
    auto all = All();
    auto const same = std::ranges::find(all, changed.key, &Library::key);
    if (same == all.end())
        all << changed;
    else
        *same = changed;
    return SaveAll(all);
}

bool Library::Remove(QString const& key)
{
    auto all = All();
    all.removeIf([&](auto const& library) { return library.key == key; });
    return SaveAll(all);
}

Library Library::MakeNew(QStringList const& folders, QString const& name)
{
    auto const all = All();
    Library library;
    int number = 1;
    while (std::ranges::any_of(all, [&](auto const& other) { return other.key == QString::number(number); }))
        ++number;
    library.key = QString::number(number);
    auto const wanted = name.isEmpty() ? QCoreApplication::translate("Vitre::Library", "New Library") : name;
    library.name = wanted;
    for (int i = 2; std::ranges::any_of(all, [&](auto const& other) { return other.name == library.name; }); ++i)
        library.name = QStringLiteral("%1 (%2)").arg(wanted).arg(i);
    library.folders = folders;
    library.save = folders.value(0);
    return library;
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "Favorites.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/Libraries.h>
#include <LibVitreShell/Places.h>

#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreShell/Launcher.h>

#include <optional>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMimeData>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace Vitre::Favorites {

static QString const s_mimeType = QStringLiteral("application/x-vitre32-places");
static QString const s_recent = QStringLiteral("recent:/");

// Each version has its own, as they begin with others.
static std::string Section() { return XdgPaths::IsSince("7") ? "Favorites 7" : "Favorites Vista"; }

static ConfigFile Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }

static std::optional<DesktopEntry> ShortcutOf(QString const& place)
{
    if (!Launcher::IsLauncher(QFileInfo(place)))
        return {};
    auto const file = ConfigFile::Load(place.toStdString());
    return file ? DesktopEntry::FromConfig(*file, QFileInfo(place).fileName().toStdString(), QLocale().name().toStdString()) : std::nullopt;
}

bool IsShortcut(QString const& place) { return ShortcutOf(place).has_value(); }

QString Entry::Name() const
{
    if (!name.isEmpty())
        return name;
    if (place == s_recent)
        return QCoreApplication::translate("Vitre::MainWindow", "Recent Places");
    auto const shortcut = ShortcutOf(place);
    return shortcut ? QString::fromStdString(shortcut->name) : NameOfPlace(place);
}

QIcon Entry::Icon() const
{
    if (place == s_recent)
        return QIcon::fromTheme(QStringLiteral("document-open-recent"));
    auto const shortcut = ShortcutOf(place);
    return shortcut ? Launcher::IconFor(&*shortcut) : IconOfPlace(place);
}

// A shortcut that only opens a folder or a page is that place itself.
static QString Meant(QString const& place)
{
    auto const shortcut = ShortcutOf(place);
    auto const command = shortcut ? shortcut->Command() : std::vector<std::string> {};
    if (command.size() != 2 || !command[0].ends_with("/FileManager"))
        return place;
    auto const target = QString::fromStdString(command[1]);
    return CanBe(target) ? target : place;
}

static QList<Entry> Standard(ConfigFile const& settings)
{
    QList<Entry> entries;
    auto const add = [&](QString const& place) {
        if (!place.isEmpty() && std::ranges::none_of(entries, [&](auto const& entry) { return entry.place == place; }))
            entries << Entry { place, {} };
    };
    using Where = QStandardPaths;
    if (XdgPaths::IsSince("7")) {
        add(Where::writableLocation(Where::DesktopLocation));
        add(Where::writableLocation(Where::DownloadLocation));
        add(s_recent);
        add(QDir::homePath());
    } else {
        for (auto const place : { Where::DocumentsLocation, Where::PicturesLocation, Where::MusicLocation, Where::DownloadLocation })
            add(Where::writableLocation(place));
    }
    // Those of the menu Favorites of Windows 2000 and XP
    for (int i = 1; auto const place = settings.Get("Favorites", "Place" + std::to_string(i)); ++i)
        add(QString::fromStdString(*place));
    return entries;
}

QList<Entry> All()
{
    auto const settings = Settings();
    auto const section = Section();
    if (!settings.GetBool(section, "Changed").value_or(false))
        return Standard(settings);
    QList<Entry> entries;
    for (int i = 1; auto const place = settings.Get(section, "Place" + std::to_string(i)); ++i)
        entries << Entry { QString::fromStdString(*place), QString::fromStdString(settings.Get(section, "Name" + std::to_string(i)).value_or("")) };
    return entries;
}

void Save(QList<Entry> const& entries)
{
    auto settings = Settings();
    auto const section = Section();
    settings.RemoveSection(section);
    settings.Set(section, "Changed", "true");
    for (int i = 1; auto const& entry : entries) {
        settings.Set(section, "Place" + std::to_string(i), entry.place.toStdString());
        if (!entry.name.isEmpty())
            settings.Set(section, "Name" + std::to_string(i), entry.name.toStdString());
        ++i;
    }
    settings.Save(XdgPaths::SettingsFile());
}

void Restore()
{
    auto entries = All();
    // As in Windows, those that the user has added stay.
    auto standard = Standard(ConfigFile {});
    for (auto const& entry : std::as_const(entries)) {
        if (std::ranges::none_of(standard, [&](auto const& other) { return other.place == entry.place; }))
            standard << entry;
    }
    Save(standard);
}

bool CanBe(QString const& place)
{
    if (place.startsWith(QLatin1Char('/')))
        return QFileInfo(place).isDir() || IsShortcut(place);
    return place == ComputerPlace || place == LibrariesPlace || place == TrashPlace || (place.startsWith(ControlPlace) && (!place.startsWith(ControlPlace + QStringLiteral("Library-")) || Library::FindPage(place.mid(ControlPlace.size()))));
}

bool Has(QString const& place)
{
    return std::ranges::any_of(All(), [&](auto const& entry) { return entry.place == place; });
}

void Add(QStringList const& places, QString const& before)
{
    auto entries = All();
    QList<Entry> added;
    for (auto const& place : places) {
        if (!CanBe(place) && place != s_recent)
            continue;
        auto const known = std::ranges::find(entries, place, &Entry::place);
        added << (known != entries.end() ? *known : Entry { place, {} });
    }
    if (added.isEmpty() || places.contains(before))
        return;
    entries.removeIf([&](auto const& entry) { return places.contains(entry.place); });
    auto at = std::ranges::find(entries, before, &Entry::place) - entries.begin();
    for (auto const& entry : added)
        entries.insert(at++, entry);
    Save(entries);
}

void Remove(QString const& place)
{
    auto entries = All();
    entries.removeIf([&](auto const& entry) { return entry.place == place; });
    Save(entries);
}

void Rename(QString const& place, QString const& name)
{
    auto entries = All();
    for (auto& entry : entries) {
        if (entry.place == place)
            entry.name = name == Entry { place, {} }.Name() ? QString() : name;
    }
    Save(entries);
}

void Sort()
{
    auto entries = All();
    std::ranges::stable_sort(entries, [](auto const& a, auto const& b) { return a.Name().localeAwareCompare(b.Name()) < 0; });
    Save(entries);
}

QMimeData* MakeDrag(QStringList const& places)
{
    // No files, or a drive that is dropped on a folder would be copied into it.
    auto* data = new QMimeData;
    data->setData(s_mimeType, places.join(QLatin1Char('\n')).toUtf8());
    return data;
}

QStringList PlacesOf(QMimeData const* data)
{
    if (!data)
        return {};
    auto places = data->hasFormat(s_mimeType) ? QString::fromUtf8(data->data(s_mimeType)).split(QLatin1Char('\n'), Qt::SkipEmptyParts) : FileClipboard::FilesOf(data);
    for (auto& place : places)
        place = Meant(place);
    // All of them, or nothing: a file can't be one.
    if (std::ranges::any_of(places, [](auto const& place) { return !CanBe(place) && place != s_recent; }))
        places.clear();
    return places;
}

}

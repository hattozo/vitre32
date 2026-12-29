// SPDX-License-Identifier: BSD-2-Clause
#include "StartupItems.h"

#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreCore/XdgPaths.h>

#include <QDate>
#include <QProcess>
#include <QStringList>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <set>

namespace Vitre {

static std::filesystem::path OwnAutostart() { return XdgPaths::ConfigHome() / "autostart"; }

std::filesystem::path WhenDisabledFile() { return XdgPaths::SettingsFile().parent_path() / "SystemConfiguration.ini"; }

void NoteStartup(ConfigFile& own, StartupItem const& item, bool isOn)
{
    if (isOn)
        own.Remove("Startup", item.id.toStdString());
    else
        own.Set("Startup", item.id.toStdString(), QDate::currentDate().toString(Qt::ISODate).toStdString());
}

QList<StartupItem> ReadStartup(ConfigFile const& own)
{
    namespace fs = std::filesystem;
    QList<StartupItem> items;
    std::vector<fs::path> directories { OwnAutostart() };
    auto const* system = std::getenv("XDG_CONFIG_DIRS");
    for (auto const& directory : QString::fromLocal8Bit(system && *system ? system : "/etc/xdg").split(QLatin1Char(':'), Qt::SkipEmptyParts))
        directories.push_back(fs::path(directory.toStdString()) / "autostart");
    std::set<std::string> seen;
    for (auto const& directory : directories) {
        std::error_code ec;
        for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
            auto const id = it->path().filename().string();
            if (it->path().extension() != ".desktop" || !seen.insert(id).second)
                continue;
            auto file = ConfigFile::Load(it->path());
            if (!file)
                continue;
            static constexpr char const* section = "Desktop Entry";
            // Is it for this desktop at all? What is hidden can't say.
            bool const isOff = file->GetBool(section, "Hidden").value_or(false) || file->GetBool(section, "X-GNOME-Autostart-enabled") == false;
            // One that only turns off that of the system has nothing else in it.
            auto const only = file->Get(section, "X-Vitre32-Only").value_or("");
            auto source = *file;
            auto where = directory;
            if (!only.empty()) {
                if (auto const original = ConfigFile::Load(only)) {
                    source = *original;
                    where = fs::path(only).parent_path();
                }
            }
            auto look = source;
            look.Remove(section, "Hidden");
            look.Remove(section, "NoDisplay");
            auto const entry = DesktopEntry::FromConfig(look, id, "");
            if (!entry || entry->hidden)
                continue;
            StartupItem item;
            item.id = QString::fromStdString(id);
            item.name = QString::fromStdString(entry->name.empty() ? id : entry->name);
            item.command = QString::fromStdString(source.Get(section, "Exec").value_or(""));
            item.icon = QString::fromStdString(entry->icon);
            item.program = QProcess::splitCommand(item.command).value(0);
            item.directory = QString::fromStdString(where.string());
            item.isOn = item.wasOn = !isOff;
            item.disabledAt = QString::fromStdString(own.Get("Startup", id).value_or(""));
            items << item;
        }
    }
    std::ranges::sort(items, [](auto const& a, auto const& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    return items;
}

bool TurnStartup(StartupItem const& item, bool isOn)
{
    namespace fs = std::filesystem;
    static constexpr char const* section = "Desktop Entry";
    auto const own = OwnAutostart() / item.id.toStdString();
    auto const original = fs::path(item.directory.toStdString()) / item.id.toStdString();
    std::error_code ec;
    auto file = ConfigFile::Load(own);
    if (isOn && file && file->Get(section, "X-Vitre32-Only"))
        return fs::remove(own, ec); // and that of the system counts again
    if (!file) {
        if (isOn)
            return true;
        file = ConfigFile {};
        file->Set(section, "Type", "Application");
        file->Set(section, "Name", item.name.toStdString());
        file->Set(section, "X-Vitre32-Only", original.string());
    }
    if (isOn) {
        file->Remove(section, "Hidden");
        file->Remove(section, "X-GNOME-Autostart-enabled");
    } else {
        file->Set(section, "Hidden", "true");
    }
    return file->Save(own);
}

}

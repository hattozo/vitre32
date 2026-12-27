// SPDX-License-Identifier: BSD-2-Clause
#include "Usage.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>

namespace Vitre {

static constexpr char const* s_section = "Programs";
static constexpr char const* s_forgotten = "Forgotten"; // what the user took out
static std::filesystem::path File() { return XdgPaths::SettingsFile().parent_path() / "Usage.ini"; }

// In Windows 7, the user can turn it off.
static bool IsOn() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("StartMenu", "KeepPrograms").value_or(true); }

void CountUse(QString const& id)
{
    if (!IsOn())
        return;
    auto file = ConfigFile::Load(File()).value_or(ConfigFile {});
    auto const key = id.toStdString();
    int const count = std::clamp(file.GetInt(s_section, key).value_or(0), 0, 1000000) + 1;
    file.Set(s_section, key, std::to_string(count));
    file.Remove(s_forgotten, key);
    // What was used once long ago makes room for something new.
    if (count >= 60) {
        for (auto const& other : file.Keys(s_section)) {
            if (int const half = file.GetInt(s_section, other).value_or(0) / 2; half > 0)
                file.Set(s_section, other, std::to_string(half));
            else
                file.Remove(s_section, other);
        }
    }
    file.Save(File());
}

void ForgetUse(QString const& id)
{
    auto file = ConfigFile::Load(File()).value_or(ConfigFile {});
    file.Remove(s_section, id.toStdString());
    file.Set(s_forgotten, id.toStdString(), "true");
    file.Save(File());
}

bool IsForgotten(QString const& id) { return ConfigFile::Load(File()).value_or(ConfigFile {}).GetBool(s_forgotten, id.toStdString()).value_or(false); }

QStringList MostUsed()
{
    if (!IsOn())
        return {};
    auto const file = ConfigFile::Load(File()).value_or(ConfigFile {});
    auto keys = file.Keys(s_section);
    std::stable_sort(keys.begin(), keys.end(), [&](auto const& a, auto const& b) { return file.GetInt(s_section, a).value_or(0) > file.GetInt(s_section, b).value_or(0); });
    QStringList ids;
    for (auto const& key : keys)
        ids << QString::fromStdString(key);
    return ids;
}

}

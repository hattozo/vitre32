// SPDX-License-Identifier: BSD-2-Clause
#include "WinePrefixes.h"

#include "ConfigFile.h"
#include "XdgPaths.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace Vitre {

namespace fs = std::filesystem;

std::vector<fs::path> WinePrefixes()
{
    std::vector<fs::path> paths;
    auto const* chosen = std::getenv("WINEPREFIX");
    paths.push_back(chosen && *chosen ? fs::path(chosen) : XdgPaths::Home() / ".wine");
    if (auto const settings = ConfigFile::Load(XdgPaths::SettingsFile())) {
        std::istringstream list(settings->Get("Wine", "Prefixes").value_or(""));
        for (std::string path; std::getline(list, path, ':');)
            paths.emplace_back(path);
    }
    std::vector<fs::path> prefixes;
    for (auto const& path : paths) {
        std::error_code ec;
        auto const real = fs::canonical(path, ec);
        if (ec || !path.is_absolute() || !fs::is_regular_file(real / "system.reg", ec))
            continue;
        if (std::find(prefixes.begin(), prefixes.end(), real) == prefixes.end())
            prefixes.push_back(real);
    }
    return prefixes;
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "ExtensionManifest.h"

#include <algorithm>

namespace Vitre32 {

// Ids become file names, so they must not be able to form a path like "..".
static bool IsValidId(std::string_view id)
{
    auto const allowed = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
    };
    return !id.empty() && id.size() <= 128 && id.front() != '.' && std::all_of(id.begin(), id.end(), allowed);
}

std::optional<ExtensionManifest> ExtensionManifest::FromConfig(ConfigFile const& file, std::string& error)
{
    ExtensionManifest manifest;
    manifest.id = file.Get("Extension", "Id").value_or("");
    if (!IsValidId(manifest.id)) {
        error = "missing or invalid Id";
        return {};
    }
    manifest.name = file.Get("Extension", "Name").value_or(manifest.id);
    manifest.version = file.Get("Extension", "Version").value_or("");
    if (file.GetInt("Extension", "ApiVersion") != CurrentApiVersion) {
        error = "ApiVersion must be " + std::to_string(CurrentApiVersion);
        return {};
    }

    auto const list = file.Get("Extension", "Capabilities").value_or("");
    std::string_view rest = list;
    while (!rest.empty()) {
        auto const end = rest.find(',');
        auto name = rest.substr(0, end);
        rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
        while (name.starts_with(' '))
            name.remove_prefix(1);
        while (name.ends_with(' '))
            name.remove_suffix(1);
        auto const capability = ParseCapability(name);
        if (!capability) {
            error = "unknown capability '" + std::string(name) + "'";
            return {};
        }
        manifest.capabilities = manifest.capabilities | *capability;
    }
    return manifest;
}

}

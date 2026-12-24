// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Capability.h"

#include <LibVitre32Core/ConfigFile.h>

#include <optional>
#include <string>

namespace Vitre32 {

// An extension's Extension.ini:
//
//   [Extension]
//   Id=org.example.clock
//   Name=Clock
//   Version=1.0
//   ApiVersion=1
//   Capabilities=TaskbarApplets,ReadWindows
struct ExtensionManifest {
    static constexpr int CurrentApiVersion = 1;

    std::string id;
    std::string name;
    std::string version;
    Capabilities capabilities;

    // An unknown capability is an error, so that a typo or a newer extension
    // fails visibly instead of running without something it needs.
    static std::optional<ExtensionManifest> FromConfig(ConfigFile const&, std::string& error);
};

}

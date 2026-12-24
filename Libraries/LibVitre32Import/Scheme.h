// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "SetupInf.h"

#include <LibVitre32Core/ConfigFile.h>

#include <array>

namespace Vitre32::Import {

// The colors in the order of Windows' COLOR_ constants.
inline constexpr std::array<char const*, 29> SystemColorNames {
    "Scrollbar", "Background", "ActiveTitle", "InactiveTitle", "Menu", "Window", "WindowFrame", "MenuText", "WindowText", "TitleText",
    "ActiveBorder", "InactiveBorder", "AppWorkSpace", "Hilight", "HilightText", "ButtonFace", "ButtonShadow", "GrayText", "ButtonText",
    "InactiveTitleText", "ButtonHilight", "ButtonDkShadow", "ButtonLight", "InfoText", "InfoWindow", "ButtonAlternateFace",
    "HotTrackingColor", "GradientActiveTitle", "GradientInactiveTitle"
};

// Decodes one value of Control Panel\Appearance\Schemes. Throws Error.
ConfigFile ReadScheme(std::string const& name, Bytes);

// The colors, sizes and fonts that Windows is installed with.
ConfigFile ReadDefaultScheme(std::string const& name, SetupInf const&);

}

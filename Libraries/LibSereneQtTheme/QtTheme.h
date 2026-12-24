// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneTheme/Theme.h>

#include <QFont>
#include <QPalette>

namespace Serene {

QPalette MakePalette(Theme const&);
QPalette MakeToolTipPalette(Theme const&);
QPalette MakeMenuPalette(Theme const&);

// As chosen in the settings; see FontSettings.
enum class FontKind { System, Title, Fixed };
QFont LoadFont(FontKind);

}

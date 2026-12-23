// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneTheme/Theme.h>

#include <QFont>
#include <QPalette>

namespace Serene {

QPalette MakePalette(Theme const&);
QPalette MakeToolTipPalette(Theme const&);
QPalette MakeMenuPalette(Theme const&);

// From the settings file:
//
//   [Fonts]
//   Family=Sans Serif
//   Size=10
//   FixedFamily=Monospace
//   FixedSize=10
//   Antialias=true
enum class FontKind { System, Title, Fixed };
QFont LoadFont(FontKind);

}

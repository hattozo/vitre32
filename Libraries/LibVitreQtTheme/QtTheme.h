// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

#include <QFont>
#include <QPalette>

namespace Vitre {

QPalette MakePalette(Theme const&);
QPalette MakeToolTipPalette(Theme const&);
QPalette MakeMenuPalette(Theme const&);

// As chosen in the settings; see FontSettings.
enum class FontKind { System, Title, Menu, Fixed };
QFont LoadFont(FontKind);
// Those have their size in pixels, for which Qt has no size in points.
int PointSizeOf(QFont const&);

}

// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QWidget>

namespace Vitre {

// Which of the taskbars this is, by its visual style
inline bool HasVistaLook()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("startmiddle::button");
}

// Whether panels are translucent
inline bool HasGlassLook() { return ThemeWatcher::Instance().Current().HasGlass() && CanHaveGlass(); }

// The Start button of Windows Vista is higher than the taskbar.
static constexpr int OrbOverhang = 8;

// The upper edge of the taskbar that the widget is in, on the screen
inline int TopOfTaskbar(QWidget const& widget) { return widget.window()->mapToGlobal(QPoint(0, HasVistaLook() ? OrbOverhang : 0)).y(); }

}

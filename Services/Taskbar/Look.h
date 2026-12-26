// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QMargins>
#include <QScreen>
#include <QWidget>

#include <algorithm>

namespace Vitre {

// Which of the taskbars this is, by its visual style
inline bool HasVistaLook()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("startmiddle::button");
}

// That of Windows 7: higher, with large icons, and one button for each program
inline bool HasSevenLook() { return HasVistaLook() && ThemeWatcher::Instance().Current().GetSkin()->Has("taskband2.button"); }

// Whether panels are translucent
inline bool HasGlassLook() { return ThemeWatcher::Instance().Current().HasGlass() && CanHaveGlass(); }

// The Start button of Windows Vista is higher than the taskbar. That of 7 is, too,
// but is cut off there.
static constexpr int OrbOverhang = 8;

// The edge of the screen where the taskbar is. TaskbarWindow sets it.
inline Qt::Edge BarEdge = Qt::BottomEdge;
inline bool IsVerticalBar() { return BarEdge == Qt::LeftEdge || BarEdge == Qt::RightEdge; }

// How much of the window is only there for the Start button
inline QMargins OrbMargins()
{
    int const overhang = HasVistaLook() && !HasSevenLook() ? OrbOverhang : 0;
    return { 0, BarEdge == Qt::BottomEdge ? overhang : 0, 0, BarEdge == Qt::TopEdge ? overhang : 0 };
}

// The taskbar that the widget is in, on the screen
inline QRect BarOnScreen(QWidget const& widget)
{
    auto const* window = widget.window();
    return QRect(window->mapToGlobal(QPoint(0, 0)), window->size()).marginsRemoved(OrbMargins());
}

// Where something of that size opens from the taskbar: at the point along it, or
// ending there.
inline QPoint BesideTaskbar(QWidget const& widget, QPoint at, QSize size, bool endsThere = false)
{
    auto const bar = BarOnScreen(widget);
    auto const screen = widget.window()->screen()->geometry();
    QPoint corner = endsThere ? at - QPoint(size.width(), size.height()) : at;
    switch (BarEdge) {
    case Qt::BottomEdge:
        corner.setY(bar.top() - size.height());
        break;
    case Qt::TopEdge:
        corner.setY(bar.bottom() + 1);
        break;
    case Qt::LeftEdge:
        corner.setX(bar.right() + 1);
        break;
    case Qt::RightEdge:
        corner.setX(bar.left() - size.width());
        break;
    }
    if (IsVerticalBar())
        corner.setY(std::max(screen.top(), std::min(corner.y(), screen.bottom() + 1 - size.height())));
    else
        corner.setX(std::max(screen.left(), std::min(corner.x(), screen.right() + 1 - size.width())));
    return corner;
}

}

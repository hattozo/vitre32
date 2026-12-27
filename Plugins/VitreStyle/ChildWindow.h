// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Theme.h>

#include <QRegion>
#include <QStyle>

class QPainter;
class QStyleOption;
class QStyleOptionComplex;
class QStyleOptionTitleBar;

namespace Vitre::ChildWindow {

// Windows within a window, such as the forms of Qt Designer. Since Windows Vista they have
// the opaque frame of "Windows Vista Basic", also with glass, as the DWM only knows whole
// windows.
bool HasFrame(Theme const&);
int Border(Theme const&);
void DrawTitle(QPainter&, QStyleOptionTitleBar const&, Theme const&);
void DrawFrame(QPainter&, QStyleOption const&, Theme const&);
// Where a button, the icon or the text is
QRect PlaceOf(QStyleOptionTitleBar const&, QStyle::SubControl, Theme const&);
// The round corners
QRegion Shape(QRect const&, Theme const&);
// The buttons at the end of the menu bar while a window is maximized
bool DrawMenuButtons(QPainter&, QStyleOptionComplex const&, QStyle const&, QWidget const*, Theme const&);

}

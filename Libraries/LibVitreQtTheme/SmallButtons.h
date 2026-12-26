// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QRect>

class QPainter;

namespace Vitre {

// The colorful buttons of Windows Vista without its visual style: the blue one of
// search fields, with a cross once there is text, and the green one that reloads.
void DrawFindButton(QPainter&, QRect const&, bool isCross);
void DrawReloadButton(QPainter&, QRect const&);

}

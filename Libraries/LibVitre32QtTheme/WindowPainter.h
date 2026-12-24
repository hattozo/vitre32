// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Theme/BevelPainter.h>

#include <QFont>
#include <QIcon>
#include <QPoint>
#include <QSize>
#include <QString>

class QPainter;

namespace Vitre32 {

// Draws a window like the compositor does, for pictures and previews. The
// font is the titlebar's. Returns where its content is.
QRect DrawWindow(QPainter&, QPoint corner, QSize content, Theme const&, WindowState, QString const& title, QIcon const&, QFont const&, int buttons);

}

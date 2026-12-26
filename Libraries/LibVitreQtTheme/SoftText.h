// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QColor>
#include <QFont>
#include <QPoint>
#include <QString>

class QPainter;
class QRect;

namespace Vitre {

// The larger letters of Windows XP: smooth, but hinted
QFont SoftFont(QString const& family, int pixels, bool italic = false);
// White or another color, with the soft shadow that Windows calls "continuous".
// The point is where the letters stand.
void DrawSoftText(QPainter&, QPoint, QString const& text, QFont const&, QColor const& color, QColor const& shadow);
// Light letters on glass, with the font and pen of the painter. Since Windows 7 they
// are as strong there as on something opaque, where the gamma of screens counts.
void DrawTextOnGlass(QPainter&, QRect const&, int flags, QString const& text);

}

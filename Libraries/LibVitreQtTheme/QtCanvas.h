// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Canvas.h>

#include <QColor>
#include <QPoint>
#include <QRect>

class QPainter;
class QPixmap;

namespace Vitre {

inline QColor ToQColor(Color c) { return QColor(c.r, c.g, c.b, c.a); }
inline Rect FromQRect(QRect const& r) { return { r.x(), r.y(), r.width(), r.height() }; }
inline QRect ToQRect(Rect const& r) { return { r.x, r.y, r.width, r.height }; }

// A hovered icon: it lifts off, a little brighter, and leaves a shadow.
// `behind` is the color of the area that it lies on.
void DrawLiftedIcon(QPainter&, QPoint, QPixmap const&, Color behind, bool brighten);

// As SerenityOS shows hovered icons in views.
QPixmap Brightened(QPixmap const&);

class QtCanvas final : public Canvas {
public:
    explicit QtCanvas(QPainter& painter)
        : m_painter(painter)
    {
    }

    void FillRect(Rect const&, Color) override;
    void DrawPixels(Rect const&, std::uint32_t const*) override;
    void FillDither(Rect const&, Color a, Color b) override;

private:
    QPainter& m_painter;
};

}

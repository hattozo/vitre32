// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneTheme/Canvas.h>

#include <QColor>
#include <QRect>

class QPainter;

namespace Serene {

inline QColor ToQColor(Color c) { return QColor(c.r, c.g, c.b, c.a); }
inline Rect FromQRect(QRect const& r) { return { r.x(), r.y(), r.width(), r.height() }; }
inline QRect ToQRect(Rect const& r) { return { r.x, r.y, r.width, r.height }; }

class QtCanvas final : public Canvas {
public:
    explicit QtCanvas(QPainter& painter)
        : m_painter(painter)
    {
    }

    void FillRect(Rect const&, Color) override;
    void FillDither(Rect const&, Color a, Color b) override;

private:
    QPainter& m_painter;
};

}

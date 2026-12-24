// SPDX-License-Identifier: BSD-2-Clause
#include "WindowPainter.h"

#include "QtCanvas.h"

#include <QPainter>

namespace Vitre32 {

QRect DrawWindow(QPainter& painter, QPoint corner, QSize content, Theme const& theme, WindowState state, QString const& title, QIcon const& icon, QFont const& font, int buttons)
{
    painter.save();
    painter.translate(corner);
    painter.setFont(font);
    QtCanvas canvas(painter);
    auto const layout = BevelPainter::LayoutWindow(content.width(), content.height(), buttons, theme);
    auto const text = painter.fontMetrics().elidedText(title, Qt::ElideRight, layout.text.width);
    BevelPainter::DrawWindowFrame(canvas, layout.frame, theme);
    BevelPainter::DrawTitleBar(canvas, layout, theme, state, painter.fontMetrics().horizontalAdvance(text));
    icon.paint(&painter, ToQRect(layout.icon));
    auto const colors = BevelPainter::ColorsFor(state, theme);
    painter.setPen(ToQColor(colors.shadow));
    painter.drawText(ToQRect(layout.text).translated(1, 1), Qt::AlignVCenter | Qt::AlignLeft, text);
    painter.setPen(ToQColor(colors.text));
    painter.drawText(ToQRect(layout.text), Qt::AlignVCenter | Qt::AlignLeft, text);
    static constexpr PixelGlyph glyphs[] = { PixelGlyph::Close, PixelGlyph::Maximize, PixelGlyph::Minimize };
    for (int i = 0; i < buttons && i < 3; ++i)
        BevelPainter::DrawTitleButton(canvas, layout.buttons[std::size_t(i)], theme, glyphs[i], {});
    painter.fillRect(ToQRect(layout.content), ToQColor(theme[ColorRole::Window]));
    painter.restore();
    return ToQRect(layout.content).translated(corner);
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "WindowPainter.h"

#include "QtCanvas.h"

#include <QPainter>

namespace Vitre {

QRect DrawWindow(QPainter& painter, QPoint corner, QSize content, Theme const& theme, WindowState state, QString const& title, QIcon const& icon, QFont const& font, int buttons, std::optional<bool> resizable)
{
    bool const canResize = resizable.value_or(!icon.isNull());
    painter.save();
    painter.translate(corner);
    painter.setFont(font);
    QtCanvas canvas(painter);
    auto const layout = StylePainter::LayoutWindow(content.width(), content.height(), buttons, theme, canResize, !icon.isNull());
    auto const text = painter.fontMetrics().elidedText(title, Qt::ElideRight, layout.text.width);
    StylePainter::DrawWindowFrame(canvas, layout.frame, theme, state, canResize);
    StylePainter::DrawTitleBar(canvas, layout, theme, state);
    icon.paint(&painter, ToQRect(layout.icon));
    auto const colors = StylePainter::ColorsFor(state, theme);
    if (colors.textShadow.a) {
        painter.setPen(ToQColor(colors.textShadow));
        painter.drawText(ToQRect(layout.text).translated(1, 1), Qt::AlignVCenter | Qt::AlignLeft, text);
    }
    painter.setPen(ToQColor(colors.text));
    painter.drawText(ToQRect(layout.text), Qt::AlignVCenter | Qt::AlignLeft, text);
    static constexpr PixelGlyph glyphs[] = { PixelGlyph::Close, PixelGlyph::Maximize, PixelGlyph::Minimize };
    for (int i = 0; i < buttons && i < 3; ++i)
        StylePainter::DrawTitleButton(canvas, layout.buttons[std::size_t(i)], theme, glyphs[i], {}, state);
    painter.fillRect(ToQRect(layout.content), ToQColor(theme[ColorRole::ButtonFace]));
    painter.restore();
    return ToQRect(layout.content).translated(corner);
}

}

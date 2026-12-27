// SPDX-License-Identifier: BSD-2-Clause
#include "ChildWindow.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/StylePainter.h>

#include <QBitmap>
#include <QImage>
#include <QPainter>
#include <QStyleOption>

#include <algorithm>

namespace Vitre::ChildWindow {

struct TitleButton {
    QStyle::SubControl control;
    PixelGlyph glyph;
};

// From right to left. Only those that Windows has get their own picture: rolling a window up
// looks like minimizing it.
static QList<TitleButton> ButtonsOf(QStyleOptionTitleBar const& bar)
{
    QList<TitleButton> buttons;
    auto const flags = bar.titleBarFlags;
    bool const isMinimized = bar.titleBarState & Qt::WindowMinimized;
    bool const isMaximized = bar.titleBarState & Qt::WindowMaximized;
    if (!(flags & Qt::WindowSystemMenuHint))
        return buttons;
    buttons << TitleButton { QStyle::SC_TitleBarCloseButton, PixelGlyph::Close };
    if (flags & Qt::WindowMaximizeButtonHint)
        buttons << (isMaximized ? TitleButton { QStyle::SC_TitleBarNormalButton, PixelGlyph::Restore } : TitleButton { QStyle::SC_TitleBarMaxButton, PixelGlyph::Maximize });
    if (flags & Qt::WindowMinimizeButtonHint)
        buttons << (isMinimized ? TitleButton { QStyle::SC_TitleBarNormalButton, PixelGlyph::Restore } : TitleButton { QStyle::SC_TitleBarMinButton, PixelGlyph::Minimize });
    if (flags & Qt::WindowShadeButtonHint)
        buttons << (isMinimized ? TitleButton { QStyle::SC_TitleBarUnshadeButton, PixelGlyph::Restore } : TitleButton { QStyle::SC_TitleBarShadeButton, PixelGlyph::Minimize });
    return buttons;
}

static WindowLayout LayoutOf(QStyleOptionTitleBar const& bar, Theme const& theme)
{
    // Lower than its titlebar, a window has no content.
    return StylePainter::LayoutWindow(std::max(0, bar.rect.width() - 2 * Border(theme)), 0, int(ButtonsOf(bar).size()), theme, true, bar.titleBarFlags & Qt::WindowSystemMenuHint);
}

bool HasFrame(Theme const& theme) { return theme.PaddedBorder() > 0 && theme.GetSkin() && theme.GetSkin()->Has("window.caption"); }
int Border(Theme const& theme) { return StylePainter::FrameWidth(theme, true); }

void DrawTitle(QPainter& painter, QStyleOptionTitleBar const& bar, Theme const& theme)
{
    auto const layout = LayoutOf(bar, theme);
    auto const state = bar.titleBarState & QStyle::State_Active ? WindowState::Active : WindowState::Inactive;
    painter.save();
    painter.translate(bar.rect.topLeft());
    painter.setClipRect(QRect(QPoint(), bar.rect.size()), Qt::IntersectClip);
    QtCanvas canvas(painter);
    if (bar.subControls & QStyle::SC_TitleBarLabel) {
        StylePainter::DrawTitleBar(canvas, layout, theme, state);
        painter.setPen(ToQColor(StylePainter::ColorsFor(state, theme).text));
        auto const text = ToQRect(layout.text);
        painter.drawText(text.adjusted(0, -4, 0, 4), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, painter.fontMetrics().elidedText(bar.text, Qt::ElideRight, text.width()));
    }
    if ((bar.subControls & QStyle::SC_TitleBarSysMenu) && !bar.icon.isNull())
        bar.icon.paint(&painter, ToQRect(layout.icon));
    auto const buttons = ButtonsOf(bar);
    for (int i = 0; i < buttons.size(); ++i) {
        if (!(bar.subControls & buttons[i].control))
            continue;
        bool const isUsed = bar.activeSubControls & buttons[i].control;
        ButtonState look;
        look.pressed = isUsed && (bar.state & QStyle::State_Sunken);
        look.hovered = isUsed && (bar.state & QStyle::State_MouseOver);
        StylePainter::DrawTitleButton(canvas, layout.buttons[std::size_t(i)], theme, buttons[i].glyph, look, state);
    }
    painter.restore();
}

void DrawFrame(QPainter& painter, QStyleOption const& option, Theme const& theme)
{
    QtCanvas canvas(painter);
    StylePainter::DrawWindowFrame(canvas, FromQRect(option.rect), theme, option.state & QStyle::State_Active ? WindowState::Active : WindowState::Inactive, true);
}

QRect PlaceOf(QStyleOptionTitleBar const& bar, QStyle::SubControl control, Theme const& theme)
{
    auto const layout = LayoutOf(bar, theme);
    auto const buttons = ButtonsOf(bar);
    QRect place;
    if (control == QStyle::SC_TitleBarLabel)
        place = ToQRect(layout.text).adjusted(0, -Border(theme), 0, Border(theme));
    else if (control == QStyle::SC_TitleBarSysMenu)
        place = ToQRect(layout.icon);
    for (int i = 0; i < buttons.size(); ++i) {
        if (buttons[i].control == control)
            place = ToQRect(layout.buttons[std::size_t(i)]);
    }
    return place.isNull() ? place : place.translated(bar.rect.topLeft());
}

QRegion Shape(QRect const& rect, Theme const& theme)
{
    int const height = std::min(rect.height(), Border(theme) + theme[MetricRole::CaptionHeight] + 1);
    QImage top(rect.width(), std::max(1, height), QImage::Format_ARGB32_Premultiplied);
    top.fill(Qt::transparent);
    QPainter painter(&top);
    QtCanvas canvas(painter);
    StylePainter::DrawTitleBar(canvas, StylePainter::LayoutWindow(std::max(0, rect.width() - 2 * Border(theme)), 0, 0, theme, true, false), theme, WindowState::Active);
    painter.end();
    return QRegion(QBitmap::fromImage(top.createAlphaMask(Qt::ThresholdDither))).united(QRect(0, height, rect.width(), std::max(0, rect.height() - height))).translated(rect.topLeft());
}

bool DrawMenuButtons(QPainter& painter, QStyleOptionComplex const& option, QStyle const& style, QWidget const* widget, Theme const& theme)
{
    auto const* skin = theme.GetSkin();
    if (!HasFrame(theme) || !skin->Has("window.mdiclosebutton"))
        return false;
    QtCanvas canvas(painter);
    for (auto const& [control, part] : { std::pair { QStyle::SC_MdiMinButton, "window.mdiminbutton" }, { QStyle::SC_MdiNormalButton, "window.mdirestorebutton" }, { QStyle::SC_MdiCloseButton, "window.mdiclosebutton" } }) {
        if (!(option.subControls & control))
            continue;
        bool const isUsed = option.activeSubControls & control;
        int const number = isUsed && (option.state & QStyle::State_Sunken) ? 2 : isUsed && (option.state & QStyle::State_MouseOver) ? 1 : 0;
        skin->Draw(canvas, FromQRect(style.subControlRect(QStyle::CC_MdiControls, &option, control, widget)), part, number);
    }
    return true;
}

}

// SPDX-License-Identifier: BSD-2-Clause
#include "Frame.h"

#include "PixelBuffer.h"

#include <algorithm>

namespace Vitre {

Frame::Frame(wlr_scene_tree* parent, SceneOwner* owner)
    : m_tree(wlr_scene_tree_create(parent))
{
    m_tree->node.data = owner;
    for (auto& strip : m_strips)
        strip = wlr_scene_buffer_create(m_tree, nullptr);
}

Frame::~Frame() { wlr_scene_node_destroy(&m_tree->node); }

Frame::Insets Frame::InsetsFor(Theme const& theme, bool maximized, bool resizable)
{
    int const border = StylePainter::FrameWidth(theme, resizable);
    int const title = theme[MetricRole::CaptionHeight] + 1;
    if (maximized)
        return { 0, title, 0, 0 };
    return { border, border + title, border, border };
}

std::vector<Frame::Button> Frame::Buttons() const
{
    // Either both of the others or none, though one may be disabled.
    if (m_look.canMaximize || m_look.canMinimize)
        return { Button::Close, Button::Maximize, Button::Minimize };
    return { Button::Close };
}

bool Frame::IsEnabled(Button button) const
{
    return button == Button::Close || (button == Button::Maximize ? m_look.canMaximize : m_look.canMinimize);
}

void Frame::DrawAll(Canvas& canvas, Theme const& theme) const
{
    StylePainter::DrawWindowFrame(canvas, m_layout.frame, theme, m_look.state, m_look.resizable);
    StylePainter::DrawTitleBar(canvas, m_layout, theme, m_look.state, m_look.maximized);

    if (!m_look.icon && HasIcon()) {
        // A tiny window.
        auto const icon = m_layout.icon;
        Rect const window { icon.x + 1, icon.y + 2, 14, 12 };
        canvas.FillRect(window, theme[ColorRole::ButtonDkShadow]);
        canvas.FillRect(window.Shrunken(1), theme[ColorRole::Window]);
        canvas.FillHorizontalGradient({ window.x + 1, window.y + 1, 12, 3 },
            theme[ColorRole::ActiveTitle], theme[ColorRole::GradientActiveTitle]);
    }

    auto const buttons = Buttons();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        auto const glyph = buttons[i] == Button::Close ? PixelGlyph::Close
            : buttons[i] == Button::Minimize           ? PixelGlyph::Minimize
            : m_look.maximized                         ? PixelGlyph::Restore
                                                       : PixelGlyph::Maximize;
        ButtonState state;
        state.enabled = IsEnabled(buttons[i]);
        state.hovered = m_look.hovered == int(buttons[i]);
        state.pressed = m_look.pressed == int(buttons[i]);
        StylePainter::DrawTitleButton(canvas, m_layout.buttons[i], theme, glyph, state, m_look.state);
    }
}

void Frame::Update(Look const& look, Theme const& theme, TextRenderer const& text, bool force)
{
    if (look == m_look && !force)
        return;
    m_look = look;
    m_layout = StylePainter::LayoutWindow(look.width, look.height, int(Buttons().size()), theme, look.resizable, HasIcon());

    auto const& frame = m_layout.frame;
    auto const& content = m_layout.content;
    std::array<Rect, 4> strips {
        Rect { 0, 0, frame.width, content.y },
        Rect { 0, content.y, content.x, content.height },
        Rect { content.Right(), content.y, frame.width - content.Right(), content.height },
        Rect { 0, content.Bottom(), frame.width, frame.height - content.Bottom() },
    };
    if (look.maximized)
        strips = { Rect { content.x, m_layout.titleBar.y, content.width, content.y - m_layout.titleBar.y }, {}, {}, {} };

    for (std::size_t i = 0; i < strips.size(); ++i) {
        auto const& strip = strips[i];
        SetPixels(m_strips[i], strip.width, strip.height, [&](std::uint32_t* pixels) {
            PixelCanvas target(pixels, strip.width, strip.height, strip.width);
            TranslatedCanvas canvas(target, -strip.x, -strip.y);
            DrawAll(canvas, theme);
            if (i != 0)
                return;
            if (look.icon && HasIcon())
                BlendIcon(pixels, strip.width, strip.height,
                    { m_layout.icon.x - strip.x, m_layout.icon.y - strip.y, WindowIcons::Size, WindowIcons::Size }, *look.icon);
            auto const colors = StylePainter::ColorsFor(look.state, theme);
            auto const rect = m_layout.text.Translated(-strip.x, -strip.y);
            if (colors.textShadow.a)
                text.Draw(pixels, strip.width, strip.height, rect.Translated(1, 1), look.title, colors.textShadow);
            text.Draw(pixels, strip.width, strip.height, rect, look.title, colors.text);
        });
        wlr_scene_node_set_position(&m_strips[i]->node, strip.x - content.x, strip.y - content.y);
    }
}

Frame::Hit Frame::HitTest(double contentX, double contentY) const
{
    int const x = int(std::floor(contentX)) + m_layout.content.x;
    int const y = int(std::floor(contentY)) + m_layout.content.y;
    auto const inside = [&](Rect const& r) { return x >= r.x && x < r.Right() && y >= r.y && y < r.Bottom(); };

    auto const buttons = Buttons();
    for (std::size_t i = 0; i < m_layout.buttons.size(); ++i) {
        if (inside(m_layout.buttons[i]) && IsEnabled(buttons[i]))
            return { Hit::Part::Button, int(buttons[i]), WLR_EDGE_NONE };
    }
    if (inside(m_layout.icon))
        return { Hit::Part::Icon };
    if (inside(m_layout.titleBar))
        return { Hit::Part::Title };
    if (m_look.maximized || !m_look.resizable || !inside(m_layout.frame))
        return {};

    // The corners reach along the borders, which are thin.
    static constexpr int corner = 16;
    auto const& frame = m_layout.frame;
    int const border = m_layout.content.x;
    bool const onSide = x < border || x >= frame.width - border;
    bool const onEnd = y < border || y >= frame.height - border;
    if (!onSide && !onEnd)
        return {};
    std::uint32_t edges = WLR_EDGE_NONE;
    if (x < (onEnd ? corner : border))
        edges |= WLR_EDGE_LEFT;
    else if (x >= frame.width - (onEnd ? corner : border))
        edges |= WLR_EDGE_RIGHT;
    if (y < (onSide ? corner : border))
        edges |= WLR_EDGE_TOP;
    else if (y >= frame.height - (onSide ? corner : border))
        edges |= WLR_EDGE_BOTTOM;
    return { Hit::Part::Edge, -1, edges };
}

}

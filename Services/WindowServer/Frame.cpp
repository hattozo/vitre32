// SPDX-License-Identifier: BSD-2-Clause
#include "Frame.h"

#include "PixelBuffer.h"
#include "SceneRenderer.h"
#include "Server.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace Vitre {

static constexpr int FadeTime = 180; // milliseconds, filmed in Windows Vista
static constexpr int FadeStep = 15;

static std::int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

Frame::Frame(Server& server, wlr_scene_tree* parent, SceneOwner* owner)
    : m_server(server)
    , m_tree(wlr_scene_tree_create(parent))
{
    m_tree->node.data = owner;
    for (auto& strip : m_strips)
        strip = wlr_scene_buffer_create(m_tree, nullptr);
}

Frame::~Frame()
{
    if (m_timer)
        wl_event_source_remove(m_timer);
    m_glass.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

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

bool Frame::Fades() const { return m_server.CurrentTheme().PaddedBorder() > 0 && m_server.CurrentTheme().GetSkin(); }

ButtonState Frame::StateOf(std::size_t i) const
{
    auto const button = Buttons()[i];
    ButtonState state;
    state.enabled = IsEnabled(button);
    state.hovered = m_look.hovered == int(button);
    state.pressed = m_look.pressed == int(button);
    return state;
}

// Draws two looks of something, `part` of the way from the first to the second.
template<typename F>
static void DrawMixed(Canvas& canvas, Rect const& rect, double part, F const& draw)
{
    if (rect.IsEmpty())
        return;
    if (part <= 0 || part >= 1) {
        draw(canvas, part >= 1);
        return;
    }
    std::array<std::vector<std::uint32_t>, 2> pixels;
    for (std::size_t i = 0; i < 2; ++i) {
        pixels[i].resize(std::size_t(rect.width) * std::size_t(rect.height));
        PixelCanvas target(pixels[i].data(), rect.width, rect.height, rect.width);
        TranslatedCanvas moved(target, -rect.x, -rect.y);
        draw(moved, i == 1);
    }
    auto const weight = std::uint32_t(part * 256);
    for (std::size_t i = 0; i < pixels[0].size(); ++i) {
        std::uint32_t mixed = 0;
        for (int shift = 0; shift < 32; shift += 8)
            mixed |= ((pixels[0][i] >> shift & 255) * (256 - weight) + (pixels[1][i] >> shift & 255) * weight + 128) >> 8 << shift;
        pixels[0][i] = mixed;
    }
    canvas.DrawPixels(rect, pixels[0].data());
}

static PixelGlyph GlyphOf(Frame::Button button, bool maximized)
{
    return button == Frame::Button::Close ? PixelGlyph::Close
        : button == Frame::Button::Minimize ? PixelGlyph::Minimize
        : maximized                         ? PixelGlyph::Restore
                                            : PixelGlyph::Maximize;
}

static GlassFrame::ButtonPlace PlaceOf(Frame::Button button, std::size_t count)
{
    using Place = GlassFrame::ButtonPlace;
    return count == 1 ? Place::Alone : button == Frame::Button::Close ? Place::Right : button == Frame::Button::Minimize ? Place::Left : Place::Middle;
}

void Frame::DrawGlassButtons(Canvas& canvas, Theme const& theme) const
{
    using State = GlassFrame::ButtonState;
    auto const buttons = Buttons();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        auto const state = StateOf(i);
        auto const draw = [&](Canvas& target, State shown) {
            GlassFrame::DrawButton(target, m_layout.buttons[i], theme, GlyphOf(buttons[i], m_look.maximized), PlaceOf(buttons[i], buttons.size()), shown, m_look.state);
        };
        if (!state.enabled || state.pressed)
            draw(canvas, state.enabled ? State::Pressed : State::Disabled);
        else
            DrawMixed(canvas, m_layout.buttons[i], m_hover[std::size_t(buttons[i])], [&](Canvas& target, bool second) { draw(target, second ? State::Hovered : State::Normal); });
    }
}

void Frame::DrawAll(Canvas& canvas, Theme const& theme) const
{
    if (m_look.glass) {
        GlassFrame::DrawBorder(canvas, m_layout.frame, theme, m_look.state, m_look.maximized, m_look.glassTop, m_look.glassBottom);
        return; // the rest comes after the light behind the title
    }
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
        auto const glyph = GlyphOf(buttons[i], m_look.maximized);
        auto state = StateOf(i);
        if (!Fades() || state.pressed || !state.enabled) {
            StylePainter::DrawTitleButton(canvas, m_layout.buttons[i], theme, glyph, state, m_look.state);
            continue;
        }
        DrawMixed(canvas, m_layout.buttons[i], m_hover[std::size_t(buttons[i])], [&](Canvas& target, bool second) {
            state.hovered = second;
            StylePainter::DrawTitleButton(target, m_layout.buttons[i], theme, glyph, state, m_look.state);
        });
    }
}

std::array<Rect, 4> Frame::Strips() const
{
    auto const& frame = m_layout.frame;
    auto const& content = m_layout.content;
    if (m_look.maximized)
        return { Rect { content.x, m_layout.titleBar.y, content.width, content.y - m_layout.titleBar.y }, {}, {}, {} };
    return {
        Rect { 0, 0, frame.width, content.y },
        Rect { 0, content.y, content.x, content.height },
        Rect { content.Right(), content.y, frame.width - content.Right(), content.height },
        Rect { 0, content.Bottom(), frame.width, frame.height - content.Bottom() },
    };
}

void Frame::DrawTop(Theme const& theme, TextRenderer const& text)
{
    auto const strip = Strips()[0];
    SetPixels(m_strips[0], strip.width, strip.height, [&](std::uint32_t* pixels) {
        PixelCanvas target(pixels, strip.width, strip.height, strip.width);
        TranslatedCanvas canvas(target, -strip.x, -strip.y);
        DrawAll(canvas, theme);
        auto const colors = StylePainter::ColorsFor(m_look.state, theme);
        auto textColor = colors.text;
        auto const rect = m_layout.text.Translated(-strip.x, -strip.y);
        if (m_look.glass) {
            if (m_look.maximized) {
                textColor = theme.GetSkin()->ColorOf("dwmwindow.topframe(maximized)", "textcolor", Color::FromRgb(0xffffff));
            } else if (!m_look.title.empty()) {
                auto around = m_layout.text;
                around.width = std::min(around.width, text.Measure(m_look.title));
                GlassFrame::DrawTitleLight(canvas, around, theme, m_look.state);
            }
            DrawLights(canvas, theme);
            DrawGlassButtons(canvas, theme);
        }
        if (m_look.icon && HasIcon())
            BlendIcon(pixels, strip.width, strip.height,
                { m_layout.icon.x - strip.x, m_layout.icon.y - strip.y, WindowIcons::Size, WindowIcons::Size }, *m_look.icon);
        if (colors.textShadow.a && !m_look.glass)
            text.Draw(pixels, strip.width, strip.height, rect.Translated(1, 1), m_look.title, colors.textShadow);
        text.Draw(pixels, strip.width, strip.height, rect, m_look.title, textColor, !m_look.glass);
    });
}

void Frame::DrawLights(Canvas& canvas, Theme const& theme) const
{
    auto const buttons = Buttons();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (IsEnabled(buttons[i]))
            GlassFrame::DrawButtonLight(canvas, m_layout.buttons[i], theme, GlyphOf(buttons[i], m_look.maximized), PlaceOf(buttons[i], buttons.size()), m_hover[std::size_t(buttons[i])]);
    }
}

void Frame::DrawLightsOutside(Theme const& theme)
{
    bool const isLit = m_look.glass && std::any_of(m_hover.begin(), m_hover.end(), [](double level) { return level > 0; });
    if (!isLit || m_layout.buttons.empty()) {
        if (m_lights)
            wlr_scene_node_set_enabled(&m_lights->node, false);
        return;
    }
    if (!m_lights) {
        m_lights = wlr_scene_buffer_create(m_tree, nullptr);
        m_lights->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    }
    using namespace GlassFrame;
    auto const& last = m_layout.buttons.front();
    auto const& first = m_layout.buttons.back();
    Rect const area { first.x - LightSide, first.y - LightTop, last.Right() - first.x + 2 * LightSide, LightHeight };
    SetPixels(m_lights, area.width, area.height, [&](std::uint32_t* pixels) {
        PixelCanvas target(pixels, area.width, area.height, area.width);
        TranslatedCanvas canvas(target, -area.x, -area.y);
        DrawLights(canvas, theme);
        // The top has the rest.
        auto const& frame = m_layout.frame;
        for (int y = std::max(0, frame.y - area.y); y < area.height; ++y)
            std::fill_n(pixels + y * area.width, std::clamp(frame.Right() - area.x, 0, area.width), 0u);
    });
    wlr_scene_node_set_position(&m_lights->node, area.x - m_layout.content.x, area.y - m_layout.content.y);
    wlr_scene_node_set_enabled(&m_lights->node, true);
    wlr_scene_node_raise_to_top(&m_lights->node);
}

void Frame::DrawGlassShadow(Theme const& theme)
{
    using namespace GlassFrame;
    bool const isShown = m_look.glass && !m_look.maximized;
    auto const& f = m_layout.frame;
    Rect const areas[] = {
        { f.x - ShadowLeft, f.y - ShadowTop, f.width + ShadowLeft + ShadowRight, ShadowTop },
        { f.x - ShadowLeft, f.Bottom(), f.width + ShadowLeft + ShadowRight, ShadowBottom },
        { f.x - ShadowLeft, f.y, ShadowLeft, f.height },
        { f.Right(), f.y, ShadowRight, f.height },
    };
    for (std::size_t i = 0; i < m_shadow.size(); ++i) {
        if (!isShown) {
            if (m_shadow[i])
                wlr_scene_node_destroy(&std::exchange(m_shadow[i], nullptr)->node);
            continue;
        }
        if (!m_shadow[i]) {
            m_shadow[i] = wlr_scene_buffer_create(m_tree, nullptr);
            m_shadow[i]->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
        }
        auto const& area = areas[i];
        SetPixels(m_shadow[i], area.width, area.height, [&](std::uint32_t* pixels) {
            PixelCanvas target(pixels, area.width, area.height, area.width);
            TranslatedCanvas canvas(target, -area.x, -area.y);
            DrawShadow(canvas, f, theme, m_look.state);
        });
        wlr_scene_node_set_position(&m_shadow[i]->node, area.x - m_layout.content.x, area.y - m_layout.content.y);
    }
}

void Frame::UpdateGlass(Theme const& theme, bool force)
{
    if (!m_look.glass) {
        if (std::exchange(m_glass, nullptr))
            DrawGlassShadow(theme); // takes it away
        return;
    }
    if (!m_glass) {
        // Below the content, too, which would shine into it.
        m_glass = std::make_unique<GlassNode>(m_server.GetSceneRenderer(), m_tree->node.parent);
        wlr_scene_node_lower_to_bottom(m_glass->Node());
        force = true;
    }
    auto const& f = m_layout.frame;
    auto const& c = m_layout.content;
    auto const tint = GlassFrame::TintOf(theme, m_look.state, m_look.maximized);
    Glass glass;
    auto const shown = m_look.maximized ? Strips()[0] : f;
    int const top = m_look.glassTop;
    int const bottom = m_look.glassBottom;
    glass.area = { shown.x - c.x, shown.y - c.y, shown.width, bottom > 0 && m_look.maximized ? c.height + c.y - shown.y : shown.height + (m_look.maximized ? top : 0) };
    glass.hole = { 0, top, c.width, c.height - top - bottom };
    glass.corner = m_look.maximized ? 0 : GlassFrame::CornerRadius;
    glass.tint = { float(tint.color.r) / 255, float(tint.color.g) / 255, float(tint.color.b) / 255, float(tint.opacity) };
    glass.stripes = float(tint.stripes);
    glass.parallax = float(GlassFrame::Parallax);
    m_glass->Update(glass);
    if (force)
        DrawGlassShadow(theme);
}

void Frame::Advance()
{
    auto const now = Now();
    double const step = double(now - m_lastTick) / FadeTime;
    m_lastTick = now;
    bool isDone = true;
    for (std::size_t i = 0; i < m_hover.size(); ++i) {
        double const wanted = m_look.hovered == int(i) ? 1 : 0;
        m_hover[i] = m_hover[i] < wanted ? std::min(wanted, m_hover[i] + step) : std::max(wanted, m_hover[i] - step);
        isDone = isDone && m_hover[i] == wanted;
    }
    DrawTop(m_server.CurrentTheme(), m_server.TitleText());
    DrawLightsOutside(m_server.CurrentTheme());
    if (!isDone)
        wl_event_source_timer_update(m_timer, FadeStep);
}

void Frame::Update(Look const& look, Theme const& theme, TextRenderer const& text, bool force)
{
    if (look == m_look && !force)
        return;
    // Moving the pointer over the buttons only changes the top.
    auto same = look;
    same.hovered = m_look.hovered;
    same.pressed = m_look.pressed;
    bool const onlyButtons = !force && same == m_look;
    m_look = look;
    m_layout = StylePainter::LayoutWindow(look.width, look.height, int(Buttons().size()), theme, look.resizable, HasIcon(), { look.glass, look.maximized });

    if (Fades()) {
        bool isDone = true;
        for (std::size_t i = 0; i < m_hover.size(); ++i)
            isDone = isDone && m_hover[i] == (look.hovered == int(i) ? 1 : 0);
        if (!isDone) {
            if (!m_timer) {
                m_timer = wl_event_loop_add_timer(wl_display_get_event_loop(m_server.Display()), [](void* data) {
                    static_cast<Frame*>(data)->Advance();
                    return 0;
                }, this);
            }
            m_lastTick = Now();
            wl_event_source_timer_update(m_timer, FadeStep);
        }
    } else {
        m_hover = {};
    }

    DrawTop(theme, text);
    DrawLightsOutside(theme);
    if (onlyButtons)
        return;
    UpdateGlass(theme, true);
    auto const strips = Strips();
    for (std::size_t i = 0; i < strips.size(); ++i) {
        auto const& strip = strips[i];
        if (i != 0) {
            SetPixels(m_strips[i], strip.width, strip.height, [&](std::uint32_t* pixels) {
                PixelCanvas target(pixels, strip.width, strip.height, strip.width);
                TranslatedCanvas canvas(target, -strip.x, -strip.y);
                DrawAll(canvas, theme);
            });
        }
        wlr_scene_node_set_position(&m_strips[i]->node, strip.x - m_layout.content.x, strip.y - m_layout.content.y);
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

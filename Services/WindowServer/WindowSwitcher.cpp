// SPDX-License-Identifier: BSD-2-Clause
#include "WindowSwitcher.h"

#include "PixelBuffer.h"
#include "Toplevel.h"

#include <LibVitreTheme/StylePainter.h>

#include <algorithm>

namespace Vitre {

static constexpr int s_iconSize = WindowIcons::LargeSize;
static constexpr int s_cell = 43;      // an icon with the space around it
static constexpr int s_selection = 2;  // the frame around the chosen one
static constexpr int s_columns = 7;
static constexpr int s_rows = 3; // more windows than this make it wider
// Measured from Windows 2000
static constexpr int s_left = 15; // of the icons
static constexpr int s_top = 19;
static constexpr int s_boxLeft = 14;
static constexpr int s_boxHeight = 25;
static constexpr int s_gap = 10; // between the icons and the title, and below it
static constexpr int s_minimumWidth = s_columns * s_cell; // so that titles fit

WindowSwitcher::WindowSwitcher(Server& server, std::vector<Toplevel*> windows, wlr_box const& screen)
    : m_server(server)
    , m_windows(std::move(windows))
    , m_screen(screen)
    , m_tree(wlr_scene_tree_create(server.LayerTree(Layer::Menu)))
    , m_buffer(wlr_scene_buffer_create(m_tree, nullptr))
{
    m_buffer->point_accepts_input = [](wlr_scene_buffer*, double*, double*) { return false; };
    Draw();
}

WindowSwitcher::~WindowSwitcher()
{
    m_shadow.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

void WindowSwitcher::Move(int direction)
{
    int const count = int(m_windows.size());
    m_selected = (m_selected + direction + count) % count;
    Draw();
}

bool WindowSwitcher::Remove(Toplevel* window)
{
    auto const it = std::find(m_windows.begin(), m_windows.end(), window);
    if (it == m_windows.end())
        return true;
    int const index = int(it - m_windows.begin());
    m_windows.erase(it);
    if (m_windows.empty())
        return false;
    if (m_selected > index || m_selected == int(m_windows.size()))
        --m_selected;
    Draw();
    return true;
}

void WindowSwitcher::Draw()
{
    using R = ColorRole;
    auto const& theme = m_server.CurrentTheme();
    auto const& text = m_server.TitleText();
    int const count = int(m_windows.size());
    int const columns = std::min(count, std::max(s_columns, (count + s_rows - 1) / s_rows));
    int const rows = (count + columns - 1) / columns;
    int const inner = std::max(s_minimumWidth, columns * s_cell);
    int const width = inner + 29;
    int const height = s_top + rows * s_cell + s_gap + s_boxHeight + s_gap;

    wlr_scene_node_set_position(&m_tree->node, m_screen.x + (m_screen.width - width) / 2, m_screen.y + (m_screen.height - height) / 2);
    if (auto const* images = m_server.Shadows(Server::ShadowOf::Window)) {
        if (!m_shadow)
            m_shadow = std::make_unique<Shadow>(m_tree);
        m_shadow->Update(images->For(true), { 0, 0, width, height });
    }

    SetPixels(m_buffer, width, height, [&](std::uint32_t* pixels) {
        PixelCanvas canvas(pixels, width, height, width);
        Rect const all { 0, 0, width, height };
        canvas.FillRect(all, theme[R::ButtonFace]);
        StylePainter::DrawWindowFrame(canvas, all, theme);
        for (int i = 0; i < count; ++i) {
            // A single row is in the middle.
            int const left = s_left + (rows == 1 ? (inner - columns * s_cell + 1) / 2 : 0);
            Rect const cell { left + i % columns * s_cell, s_top + i / columns * s_cell, s_cell, s_cell };
            if (i == m_selected) {
                canvas.FillRect(cell, theme[R::Hilight]);
                canvas.FillRect(cell.Shrunken(s_selection), theme[R::ButtonFace]);
            }
            int const inset = (s_cell - s_iconSize) / 2;
            BlendIcon(pixels, width, height, { cell.x + inset, cell.y + inset, s_iconSize, s_iconSize }, m_server.Icons().Large(m_windows[std::size_t(i)]->AppId()));
        }

        Rect const box { s_boxLeft, height - s_gap - s_boxHeight, inner + 1, s_boxHeight };
        StylePainter::DrawFrame(canvas, box, theme, FrameStyle::SunkenContainer);
        auto title = Selected()->Title();
        if (title.empty())
            title = Selected()->AppId();
        text.Draw(pixels, width, height, { box.x + 2, box.y + 1, box.width - 4, box.height - 2 }, title, theme[R::ButtonText]);
    });
}

}

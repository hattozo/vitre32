// SPDX-License-Identifier: BSD-2-Clause
#include "Painter.h"

#include <LibVitreTheme/StylePainter.h>

#include <algorithm>

namespace Vitre::Recovery {

using Boot::Picture;
using Paper = Letters::Paper;

// The recovery of Windows has the classic look in all versions.
static Theme const& TheTheme()
{
    static Theme const s_theme;
    return s_theme;
}

static Color ColorOf(ColorRole role) { return TheTheme()[role]; }

static Rect Intersected(Rect const& a, Rect const& b)
{
    int const x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return { x, y, std::max(0, std::min(a.Right(), b.Right()) - x), std::max(0, std::min(a.Bottom(), b.Bottom()) - y) };
}

Letters::Letters(Boot::Pictures const& pictures, std::string const& font)
    : m_sheet(pictures.Find(("letters-" + font).c_str()))
{
    auto const* widths = pictures.Find(("widths-" + font).c_str());
    if (!m_sheet || !widths || widths->width != 96 || m_sheet->width % 95 != 0) {
        m_sheet = nullptr;
        m_widths.assign(95, 6);
        return;
    }
    for (int i = 0; i < 95; ++i)
        m_widths.push_back(int(widths->At(i, 0) & 0xff));
    m_baseline = int(widths->At(95, 0) & 0xff);
    // The width and the code of each
    auto const* codes = pictures.Find(("codes-" + font).c_str());
    m_more = pictures.Find(("more-" + font).c_str());
    if (!codes || !m_more || codes->height != 2 || m_more->width != m_sheet->width / 95 * 64 || m_more->height < (codes->width + 63) / 64 * m_sheet->height) {
        m_more = nullptr;
        return;
    }
    for (int i = 0; i < codes->width; ++i) {
        m_codes.emplace(char32_t(codes->At(i, 0)), 95 + i);
        m_widths.push_back(int(codes->At(i, 1) & 0xff));
    }
}

int Letters::IndexOf(char32_t letter) const
{
    if (letter >= ' ' && letter < 127)
        return int(letter - ' ');
    auto const found = m_codes.find(letter);
    return found == m_codes.end() ? '?' - ' ' : found->second;
}

int Letters::WidthOf(std::string_view text) const
{
    int width = 0;
    for (std::size_t at = 0; at < text.size();)
        width += m_widths[std::size_t(IndexOf(NextLetter(text, at)))];
    return width;
}

std::vector<std::string> Letters::Wrap(std::string_view text, int width) const
{
    std::vector<std::string> lines;
    while (!text.empty() || lines.empty()) {
        auto const end = std::min(text.find('\n'), text.size());
        auto rest = text.substr(0, end);
        do {
            std::size_t fits = 0;
            std::size_t lastSpace = 0;
            std::size_t first = 0; // the end of the first letter
            for (int used = 0; fits < rest.size();) {
                auto next = fits;
                auto const letter = NextLetter(rest, next);
                used += m_widths[std::size_t(IndexOf(letter))];
                first = first ? first : next;
                if (letter == ' ')
                    lastSpace = fits;
                else if (used > width)
                    break;
                // Without spaces, a line may end behind nearly every letter, but none begins
                // with one of these.
                auto after = next;
                auto const following = next < rest.size() ? NextLetter(rest, after) : U' ';
                if (letter >= 0x3000 && std::u32string_view(U"、。」)ーっゃゅょッャュョァィゥェォ,.").find(following) == std::u32string_view::npos)
                    lastSpace = next;
                fits = next;
            }
            if (fits < rest.size())
                fits = lastSpace ? lastSpace : std::max(first, fits);
            lines.emplace_back(rest.substr(0, fits));
            rest.remove_prefix(fits);
            if (!rest.empty() && rest[0] == ' ')
                rest.remove_prefix(1);
        } while (!rest.empty());
        if (end == text.size())
            break;
        text.remove_prefix(end + 1);
    }
    return lines;
}

void Letters::Draw(Paper const& paper, int x, int y, std::string_view text, Color color, Rect const& clip) const
{
    if (!m_sheet)
        return;
    auto const area = Intersected(clip, { 0, 0, paper.width, paper.height });
    int const cell = m_sheet->width / 95;
    int const before = cell / 4; // room for letters that begin before their place
    int const parts[] { color.b, color.g, color.r };
    for (std::size_t at = 0; at < text.size();) {
        int const index = IndexOf(NextLetter(text, at));
        bool const isMore = index >= 95;
        auto const& sheet = isMore ? *m_more : *m_sheet;
        int const fromX = (isMore ? (index - 95) % 64 : index) * cell;
        int const fromY = isMore ? (index - 95) / 64 * m_sheet->height : 0;
        for (int row = 0; row < m_sheet->height; ++row) {
            int const toY = y - m_baseline + row;
            if (toY < area.y || toY >= area.Bottom())
                continue;
            for (int column = 0; column < cell; ++column) {
                int const toX = x - before + column;
                auto const amount = sheet.At(fromX + column, fromY + row);
                if (toX < area.x || toX >= area.Right() || !(amount & 0xffffff))
                    continue;
                auto& pixel = paper.pixels[std::size_t(toY) * std::size_t(paper.width) + std::size_t(toX)];
                std::uint32_t mixed = 0xff000000;
                for (int part = 0; part < 3; ++part) {
                    int const old = int(pixel >> (8 * part) & 255);
                    int const weight = int(amount >> (8 * part) & 255);
                    mixed |= std::uint32_t(old + ((parts[part] - old) * weight + (parts[part] >= old ? 127 : -127)) / 255) << (8 * part);
                }
                pixel = mixed;
            }
        }
        x += m_widths[std::size_t(index)];
    }
}

Painter::Painter(Boot::Pictures const& pictures)
    : m_pictures(pictures)
    , m_phrases(UnpackPhrases(pictures))
    , m_regular(pictures, "regular")
    , m_bold(pictures, "bold")
    , m_headline(pictures, "headline")
    , m_console(pictures, "console")
{
}

void Painter::PaintPicture(Paper const& paper, std::string const& name, int x, int y) const
{
    if (auto const* picture = m_pictures.Find(name.c_str()))
        PixelCanvas(paper.pixels, paper.width, paper.height, paper.width).DrawPixels({ x, y, picture->width, picture->height }, picture->pixels.data());
}

void Painter::PaintPointer(Paper const& paper, int x, int y, bool isHand) const
{
    auto const* place = m_pictures.Find(isHand ? "hand-tip" : "pointer-tip");
    if (place && place->width == 2)
        PaintPicture(paper, isHand ? "hand" : "pointer", x - int(place->At(0, 0)), y - int(place->At(1, 0)));
}

// The picture behind everything covers the screen, whatever its shape.
static void PaintBackground(Paper const& paper, Picture const* picture)
{
    if (!picture) {
        std::fill_n(paper.pixels, std::size_t(paper.width) * std::size_t(paper.height), ColorOf(ColorRole::Background).ToArgb32());
        return;
    }
    double const scale = std::max(double(paper.width) / picture->width, double(paper.height) / picture->height);
    double const left = (picture->width - paper.width / scale) / 2, top = (picture->height - paper.height / scale) / 2;
    for (int y = 0; y < paper.height; ++y) {
        double const fromY = std::clamp(top + (y + 0.5) / scale - 0.5, 0.0, picture->height - 1.0);
        int const row = int(fromY), nextRow = std::min(row + 1, picture->height - 1);
        auto const down = unsigned((fromY - row) * 256);
        for (int x = 0; x < paper.width; ++x) {
            double const fromX = std::clamp(left + (x + 0.5) / scale - 0.5, 0.0, picture->width - 1.0);
            int const column = int(fromX), nextColumn = std::min(column + 1, picture->width - 1);
            auto const across = unsigned((fromX - column) * 256);
            std::uint32_t const points[] { picture->At(column, row), picture->At(nextColumn, row), picture->At(column, nextRow), picture->At(nextColumn, nextRow) };
            std::uint32_t mixed = 0xff000000;
            for (int shift = 0; shift < 24; shift += 8) {
                auto const part = [&](int i) { return points[i] >> shift & 255; };
                mixed |= ((part(0) * (256 - across) + part(1) * across) * (256 - down) + (part(2) * (256 - across) + part(3) * across) * down) >> 16 << shift;
            }
            paper.pixels[std::size_t(y) * std::size_t(paper.width) + std::size_t(x)] = mixed;
        }
    }
}

void Painter::Paint(Paper const& paper, Desk& desk, int ticks) const
{
    PaintBackground(paper, m_pictures.Find("background"));
    auto windows = desk.Windows();
    for (std::size_t i = 0; i < windows.size(); ++i) {
        windows[i].title = Say(windows[i].title);
        for (auto& item : windows[i].items) {
            if (item.kind != Item::Kind::Picture)
                item.text = Say(item.text);
            for (auto& row : item.rows) {
                for (auto& cell : row.cells)
                    cell = Say(cell);
            }
        }
        PaintWindow(paper, desk, windows[i], i + 1 == windows.size(), ticks);
        // How many lines a text has is only known here.
        for (auto const& item : windows[i].items) {
            if (auto* original = desk.Find(windows[i].id, item.id); original && item.kind == Item::Kind::Edit)
                original->lines = item.lines;
        }
    }
}

namespace {
class Moved final : public Canvas {
public:
    Moved(Canvas& target, int x, int y)
        : m_target(target)
        , m_x(x)
        , m_y(y)
    {
    }
    void FillRect(Rect const& rect, Color color) override { m_target.FillRect(rect.Translated(m_x, m_y), color); }
    void DrawPixels(Rect const& rect, std::uint32_t const* pixels) override { m_target.DrawPixels(rect.Translated(m_x, m_y), pixels); }

private:
    Canvas& m_target;
    int m_x;
    int m_y;
};
}

void Painter::PaintWindow(Paper const& paper, Desk const& desk, Window& window, bool isLast, int ticks) const
{
    auto const place = desk.PlaceOf(window).Translated(paper.width / 2, paper.height / 2);
    auto const layout = StylePainter::LayoutWindow(window.width, window.height, 1, TheTheme(), false, !window.icon.empty());
    PixelCanvas canvas(paper.pixels, paper.width, paper.height, paper.width);
    Moved moved(canvas, place.x, place.y);
    auto const state = isLast ? WindowState::Active : WindowState::Inactive;
    StylePainter::DrawWindowFrame(moved, layout.frame, TheTheme(), state, false);
    StylePainter::DrawTitleBar(moved, layout, TheTheme(), state);
    ButtonState button;
    button.enabled = !window.cancel.empty();
    button.pressed = isLast && desk.Pressed() == -2;
    StylePainter::DrawTitleButton(moved, layout.buttons[0], TheTheme(), PixelGlyph::Close, button, state);
    if (!window.icon.empty())
        PaintPicture(paper, window.icon + "-16", place.x + layout.icon.x, place.y + layout.icon.y);
    auto const title = layout.text.Translated(place.x, place.y);
    m_bold.Draw(paper, title.x, title.y + (title.height - 13) / 2 + 11, window.title, StylePainter::ColorsFor(state, TheTheme()).text, title);
    auto const content = layout.content.Translated(place.x, place.y);
    canvas.FillRect(content, ColorOf(ColorRole::ButtonFace));
    for (std::size_t i = 0; i < window.items.size(); ++i) {
        auto& item = window.items[i];
        PaintItem(paper, item, item.place.Translated(content.x, content.y), isLast && int(i) == window.focus, isLast && int(i) == desk.Pressed(), ticks);
    }
}

static void PaintFocus(Paper const& paper, Rect const& rect)
{
    auto const invert = [&](int x, int y) {
        if ((x + y) % 2 == 0 && x >= 0 && y >= 0 && x < paper.width && y < paper.height)
            paper.pixels[std::size_t(y) * std::size_t(paper.width) + std::size_t(x)] = 0xff000000;
    };
    for (int x = rect.x; x < rect.Right(); ++x)
        invert(x, rect.y), invert(x, rect.Bottom() - 1);
    for (int y = rect.y + 1; y < rect.Bottom() - 1; ++y)
        invert(rect.x, y), invert(rect.Right() - 1, y);
}

void Painter::PaintScrollBar(Paper const& paper, Item const& item, Rect const& place) const
{
    PixelCanvas canvas(paper.pixels, paper.width, paper.height, paper.width);
    auto const& theme = TheTheme();
    Rect const bar { place.Right() - 18, place.y + 2, 16, place.height - 4 };
    StylePainter::DrawScrollTrack(canvas, bar, theme, false);
    for (bool const isUp : { true, false }) {
        Rect const button { bar.x, isUp ? bar.y : bar.Bottom() - 16, 16, 16 };
        StylePainter::DrawButton(canvas, button, theme, ButtonStyle::Scroll, {});
        StylePainter::DrawArrow(canvas, button, theme, isUp ? Arrow::Up : Arrow::Down, 4, {});
    }
    int const space = bar.height - 32;
    int const height = std::max(8, space * item.VisibleLines() / std::max(1, item.Lines()));
    int const most = std::max(1, item.Lines() - item.VisibleLines());
    StylePainter::DrawButton(canvas, { bar.x, bar.y + 16 + (space - height) * std::min(item.top, most) / most, 16, height }, theme, ButtonStyle::Scroll, {});
}

// Whether it doesn't end within a letter of UTF-8
static bool IsWhole(std::string_view text)
{
    std::size_t at = text.size();
    while (at > 0 && (std::uint8_t(text[at - 1]) & 0xc0) == 0x80)
        --at;
    if (at == 0)
        return true;
    --at;
    return NextLetter(text, at) != 0xfffd;
}

void Painter::PaintItem(Paper const& paper, Item& item, Rect const& place, bool isFocused, bool isPressed, int ticks) const
{
    PixelCanvas canvas(paper.pixels, paper.width, paper.height, paper.width);
    auto const& theme = TheTheme();
    auto const black = ColorOf(ColorRole::ButtonText);
    auto const write = [&](Letters const& letters, int lineHeight, Color color) {
        int y = place.y;
        for (auto const& line : letters.Wrap(item.text, place.width)) {
            letters.Draw(paper, place.x, y + letters.Baseline(), line, color, place);
            y += lineHeight;
        }
    };
    switch (item.kind) {
    case Item::Kind::Text:
        write(m_regular, 13, black);
        break;
    case Item::Kind::Bold:
        write(m_bold, 13, black);
        break;
    case Item::Kind::Headline:
        write(m_headline, 16, { 0, 0, 0 });
        break;
    case Item::Kind::Link: {
        // Those of the list of tools are bold and have more room.
        bool const isBold = item.isDefault || item.id.starts_with("tool-");
        auto const& letters = isBold ? m_bold : m_regular;
        Color const blue { 0, 0, 0x80 };
        int const width = letters.WidthOf(item.text);
        letters.Draw(paper, place.x, place.y + 11, item.text, blue, { place.x, place.y, width + 2, 14 });
        canvas.FillRect({ place.x, place.y + 12, width, 1 }, blue);
        if (isFocused)
            PaintFocus(paper, { place.x, place.y, width, 13 });
        break;
    }
    case Item::Kind::Button: {
        ButtonState state;
        state.enabled = item.isEnabled;
        state.pressed = isPressed;
        state.isDefault = item.isEnabled && (item.isDefault || isFocused);
        StylePainter::DrawButton(canvas, place, theme, ButtonStyle::Push, state);
        auto const text = PlainText(item.text);
        int const width = m_regular.WidthOf(text);
        int const x = place.x + (place.width - width) / 2 + isPressed;
        int const y = place.y + (place.height - 13) / 2 + isPressed;
        auto const line = [&](int by, Color color) {
            m_regular.Draw(paper, x + by, y + by + 11, text, color, place);
            if (auto const at = item.text.find('&'); at != std::string::npos && at < text.size())
                canvas.FillRect({ x + by + m_regular.WidthOf(text.substr(0, at)), y + by + 12, m_regular.WidthOf(text.substr(at, 1)), 1 }, color);
        };
        if (!item.isEnabled)
            line(1, ColorOf(ColorRole::ButtonHilight));
        line(0, item.isEnabled ? black : ColorOf(ColorRole::ButtonShadow));
        if (isFocused)
            PaintFocus(paper, place.Shrunken(4));
        break;
    }
    case Item::Kind::Check: {
        ButtonState state;
        state.enabled = item.isEnabled;
        state.pressed = isPressed;
        StylePainter::DrawCheckBox(canvas, { place.x, place.y + 1, 13, 13 }, theme, item.chosen ? StylePainter::Check::Yes : StylePainter::Check::No, state);
        auto const text = PlainText(item.text);
        m_regular.Draw(paper, place.x + 18, place.y + 12, text, item.isEnabled ? black : ColorOf(ColorRole::ButtonShadow), place);
        if (isFocused)
            PaintFocus(paper, { place.x + 16, place.y, m_regular.WidthOf(text) + 4, 15 });
        break;
    }
    case Item::Kind::Picture:
        PaintPicture(paper, item.text, place.x, place.y);
        break;
    case Item::Kind::White:
        canvas.FillRect(place, ColorOf(ColorRole::Window));
        break;
    case Item::Kind::Line:
        StylePainter::DrawEtchedLine(canvas, place, theme, true);
        break;
    case Item::Kind::Edit:
    case Item::Kind::List: {
        bool const isList = item.kind == Item::Kind::List;
        StylePainter::DrawFrame(canvas, place, theme, FrameStyle::SunkenContainer);
        auto const inside = place.Shrunken(2);
        canvas.FillRect(inside, ColorOf(isList ? ColorRole::Window : ColorRole::ButtonFace));
        std::vector<std::string> lines;
        if (!isList) {
            lines = m_regular.Wrap(item.text, place.width - 26);
            item.lines = int(lines.size());
        }
        int const head = isList ? 17 : 0;
        bool const hasBar = item.Lines() > item.VisibleLines();
        Rect const area { inside.x, inside.y + head, inside.width - (hasBar ? 16 : 0), inside.height - head };
        auto const fitted = [&](std::string text, int width) {
            while (m_regular.WidthOf(text) > width && text.size() > 3) {
                if (text.ends_with("..."))
                    text.resize(text.size() - 3);
                do
                    text.pop_back();
                while (!text.empty() && (std::uint8_t(text.back()) & 0x80) && !IsWhole(text));
                text += "...";
            }
            return text;
        };
        if (isList) {
            int x = inside.x;
            for (std::size_t column = 0, from = 0; column < item.columns.size(); ++column) {
                bool const isLastColumn = column + 1 == item.columns.size();
                int const width = isLastColumn ? inside.Right() - x : item.columns[column];
                auto const end = std::min(item.text.find('\t', from), item.text.size());
                StylePainter::DrawHeader(canvas, { x, inside.y, width, 17 }, theme, {});
                m_regular.Draw(paper, x + 6, inside.y + 13, std::string_view(item.text).substr(from, end - from), black, inside);
                from = std::min(end + 1, item.text.size());
                x += width;
            }
        }
        for (int i = 0; i <= item.VisibleLines() && item.top + i < item.Lines(); ++i) {
            auto const index = std::size_t(item.top + i);
            int const y = area.y + i * item.LineHeight();
            if (!isList) {
                m_regular.Draw(paper, area.x + 4, y + 13, lines[index], black, area);
                continue;
            }
            bool const isChosen = int(index) == item.chosen;
            if (isChosen)
                canvas.FillRect(Intersected({ area.x, y, area.width, 17 }, area), ColorOf(isFocused ? ColorRole::Hilight : ColorRole::ButtonFace));
            int x = inside.x;
            for (std::size_t column = 0; column < item.columns.size() && column < item.rows[index].cells.size(); ++column) {
                int const width = column + 1 == item.columns.size() ? area.Right() - x : item.columns[column];
                m_regular.Draw(paper, x + 6, y + 13, fitted(item.rows[index].cells[column], width - 10), ColorOf(isChosen && isFocused ? ColorRole::HilightText : ColorRole::WindowText), area);
                x += width;
            }
        }
        if (hasBar)
            PaintScrollBar(paper, item, isList ? Rect { place.x, place.y + 17, place.width, place.height - 17 } : place);
        break;
    }
    case Item::Kind::Busy: {
        StylePainter::DrawFrame(canvas, place, theme, FrameStyle::SunkenPanel);
        // As measured: a block of 40 pixels, which needs 3 seconds for the whole way
        auto const inside = place.Shrunken(1);
        if (item.chosen > 0) {
            canvas.FillRect({ inside.x + 1, inside.y + 1, (inside.width - 2) * std::min(item.chosen, 100) / 100, inside.height - 2 }, ColorOf(ColorRole::Hilight));
            break;
        }
        int const x = inside.x + (inside.width + 40) * (ticks % 90) / 90 - 40;
        canvas.FillRect(Intersected({ x, inside.y + 1, 40, inside.height - 2 }, inside), ColorOf(ColorRole::Hilight));
        break;
    }
    }
}

// All of it as the original has it on 1024x768: 80 letters of 12 pixels, 30 for a line
void Painter::Paint(Paper const& paper, MemoryTest const& test) const
{
    Color const blue { 0, 0, 0x80 }, gray { 0xc0, 0xc0, 0xc0 }, yellow { 255, 255, 0 }, white { 255, 255, 255 };
    std::fill_n(paper.pixels, std::size_t(paper.width) * std::size_t(paper.height), blue.ToArgb32());
    PixelCanvas canvas(paper.pixels, paper.width, paper.height, paper.width);
    static constexpr int letter = 12, line = 30;
    int const left = (paper.width - 80 * letter) / 2, top = (paper.height - 25 * line) / 2;
    Rect const all { 0, 0, paper.width, paper.height };
    auto const write = [&](int row, int column, std::string const& text, Color color) {
        m_console.Draw(paper, left + column * letter, top + row * line + 24, text, color, all);
    };
    auto const bar = [&](int row, int columns) { canvas.FillRect({ left, top + row * line, columns * letter, line }, gray); };
    bar(0, 80);
    write(0, 24, Say("Windows Memory Diagnostics Tool"), blue);
    auto const percent = [](int value) { return (value < 10 ? "0" : "") + std::to_string(value) + "% complete"; };
    bool const isDone = test.Percent() >= 100;
    auto const many = [&](int row, std::string const& text, Color color) {
        for (auto const& each : m_console.Wrap(Say(text), 79 * letter))
            write(row++, 0, each, color);
    };
    write(3, 0, Say(isDone ? "Windows has finished checking for memory problems." : "Windows is checking for memory problems..."), gray);
    if (!isDone)
        write(4, 0, Say("This might take several minutes."), gray);
    write(6, 0, Say("Running test pass  " + std::to_string(test.Pass()) + " of  " + std::to_string(MemoryTest::Passes) + ": " + percent(test.PassPercent())), gray);
    write(7, 0, Say("Overall test status: " + percent(test.Percent())), gray);
    bar(8, 80 * test.Percent() / 100);
    write(11, 0, Say("Status:"), gray);
    many(12, test.Errors() ? "Hardware problems were detected. To identify and repair these problems, you will need to contact the computer manufacturer." : isDone ? "No problems have been detected." : "No problems have been detected yet.", yellow);
    if (!isDone)
        many(14, "Although the test may appear inactive at times, it is still running. Please wait until testing is complete...", yellow);
    // Unlike the original, which runs without any other system, this can't reach all of it.
    write(17, 0, Say(std::to_string(test.Megabytes()) + " MB of " + std::to_string(test.AllMegabytes()) + " MB are tested, as the rest is in use."), white);
    bar(24, 80);
    write(24, 70, Say("ESC=Exit"), blue);
}

}

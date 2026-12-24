// SPDX-License-Identifier: BSD-2-Clause
#include "Terminal.h"

#include "CharacterWidth.h"

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <utility>

namespace Vitre32::VT {

static constexpr int s_maximumSize = 2000;
// Characters above Unicode's range stand for clusters, such as a letter with
// several accents.
static constexpr char32_t s_firstCluster = 0x110000;

Terminal::Terminal(Client& client, int columns, int rows)
    : m_client(client)
    , m_parser(static_cast<Parser::Handler&>(*this))
    , m_columns(std::clamp(columns, 1, s_maximumSize))
    , m_rows(std::clamp(rows, 1, s_maximumSize))
    , m_marginBottom(m_rows - 1)
{
    m_mainBuffer.lines.resize(std::size_t(m_rows));
    m_alternateBuffer.lines.resize(std::size_t(m_rows));
    ResetTabs();
}

// Cells

Cell Terminal::Blank() const
{
    Cell cell;
    cell.attributes.background = m_attributes.background;
    return cell;
}

std::vector<Cell>& Terminal::FullRow(int row)
{
    auto& cells = Row(row).cells;
    cells.resize(std::size_t(m_columns));
    return cells;
}

void Terminal::BreakWide(std::vector<Cell>& cells, int column)
{
    // Whatever begins at `column` keeps its left neighbor from being whole.
    if (column <= 0 || column >= int(cells.size()) || cells[std::size_t(column)].width != Cell::Width::Tail)
        return;
    for (int i : { column - 1, column }) {
        cells[std::size_t(i)].character = ' ';
        cells[std::size_t(i)].width = Cell::Width::Narrow;
    }
}

std::u32string Terminal::TextOf(Cell const& cell) const
{
    if (cell.width == Cell::Width::Tail)
        return {};
    if (cell.character < s_firstCluster)
        return std::u32string(1, cell.character);
    return m_clusters[cell.character - s_firstCluster];
}

std::string const& Terminal::Link(int number) const
{
    static std::string const none;
    return number > 0 && number <= int(m_links.size()) ? m_links[std::size_t(number - 1)] : none;
}

std::optional<std::uint32_t> Terminal::ChangedColor(int index) const
{
    auto const it = m_changedColors.find(index);
    return it == m_changedColors.end() ? std::nullopt : std::optional(it->second);
}

// DEC Special Graphics, from '_' to '~'.
static constexpr char32_t s_lineDrawing[] = U" ◆▒␉␌␍␊°±␤␋┘┐┌└┼⎺⎻─⎼⎽├┤┴┬│≤≥π≠£·";

void Terminal::Print(char32_t character)
{
    auto const charset = m_charsets[std::size_t(m_charset)];
    if (charset == '0' && character >= '_' && character <= '~')
        character = s_lineDrawing[character - '_'];
    else if (charset == 'A' && character == '#')
        character = U'£';

    auto& buffer = Current();
    int const width = std::min(CharacterWidth(character), m_columns);
    if (width == 0) {
        // It joins the character before it.
        int column = buffer.pendingWrap ? buffer.column : buffer.column - 1;
        auto& cells = Row(buffer.row).cells;
        if (column > 0 && column < int(cells.size()) && cells[std::size_t(column)].width == Cell::Width::Tail)
            --column;
        if (column < 0 || column >= int(cells.size()))
            return;
        auto& cell = cells[std::size_t(column)];
        auto cluster = TextOf(cell);
        if (cluster.size() >= 16)
            return;
        cluster.push_back(character);
        auto it = m_clusterNumbers.find(cluster);
        if (it == m_clusterNumbers.end()) {
            if (m_clusters.size() >= 65536)
                return;
            it = m_clusterNumbers.emplace(cluster, s_firstCluster + char32_t(m_clusters.size())).first;
            m_clusters.push_back(cluster);
        }
        cell.character = it->second;
        return;
    }

    m_lastPrinted = character;
    if (m_modes.autoWrap && (buffer.pendingWrap || buffer.column + width > m_columns)) {
        auto& line = Row(buffer.row);
        line.continues = true;
        // A wide character left a gap, which is no part of the text.
        if (!buffer.pendingWrap)
            line.cells.resize(std::size_t(buffer.column));
        buffer.column = 0;
        LineFeed();
    }
    buffer.pendingWrap = false;
    buffer.column = std::min(buffer.column, m_columns - width);
    if (m_modes.insert)
        InsertCells(width);

    auto& cells = FullRow(buffer.row);
    BreakWide(cells, buffer.column);
    BreakWide(cells, buffer.column + width);
    auto& cell = cells[std::size_t(buffer.column)];
    cell = { character, m_attributes, width == 2 ? Cell::Width::Wide : Cell::Width::Narrow };
    if (width == 2)
        cells[std::size_t(buffer.column + 1)] = { ' ', m_attributes, Cell::Width::Tail };
    buffer.column += width;
    if (buffer.column >= m_columns) {
        buffer.column = m_columns - 1;
        buffer.pendingWrap = true;
    }
}

void Terminal::Control(char control)
{
    auto& buffer = Current();
    switch (control) {
    case '\a':
        m_client.Bell();
        break;
    case '\b':
        if (buffer.column > 0 && !buffer.pendingWrap) {
            --buffer.column;
        } else if (buffer.column == 0 && m_modes.reverseWrap && buffer.row > 0) {
            --buffer.row;
            buffer.column = m_columns - 1;
        }
        buffer.pendingWrap = false;
        break;
    case '\t':
        NextTab(1);
        break;
    case '\n':
    case '\v':
    case '\f':
        if (m_modes.newline)
            buffer.column = 0;
        buffer.pendingWrap = false;
        LineFeed();
        break;
    case '\r':
        buffer.column = 0;
        buffer.pendingWrap = false;
        break;
    case 0x0e:
        m_charset = 1;
        break;
    case 0x0f:
        m_charset = 0;
        break;
    default:
        break;
    }
}

// Moving and scrolling

void Terminal::MoveTo(int row, int column)
{
    auto& buffer = Current();
    int const top = m_modes.origin ? m_marginTop : 0;
    int const bottom = m_modes.origin ? m_marginBottom : m_rows - 1;
    buffer.row = std::clamp(row + top, top, bottom);
    buffer.column = std::clamp(column, 0, m_columns - 1);
    buffer.pendingWrap = false;
}

void Terminal::MoveBy(int rows, int columns)
{
    // The margins only stop a cursor that is between them.
    auto& buffer = Current();
    int const top = buffer.row >= m_marginTop ? m_marginTop : 0;
    int const bottom = buffer.row <= m_marginBottom ? m_marginBottom : m_rows - 1;
    buffer.row = std::clamp(buffer.row + rows, top, bottom);
    buffer.column = std::clamp(buffer.column + columns, 0, m_columns - 1);
    buffer.pendingWrap = false;
}

void Terminal::LineFeed()
{
    auto& buffer = Current();
    if (buffer.row == m_marginBottom)
        ScrollUp(m_marginTop, m_marginBottom, 1, true);
    else if (buffer.row < m_rows - 1)
        ++buffer.row;
}

void Terminal::ReverseLineFeed()
{
    auto& buffer = Current();
    if (buffer.row == m_marginTop)
        ScrollDown(m_marginTop, m_marginBottom, 1);
    else if (buffer.row > 0)
        --buffer.row;
    buffer.pendingWrap = false;
}

void Terminal::ScrollUp(int top, int bottom, int count, bool toHistory)
{
    count = std::min(count, bottom - top + 1);
    if (count <= 0)
        return;
    auto& lines = Current().lines;
    Line blank;
    if (!m_attributes.background.IsDefault())
        blank.cells.assign(std::size_t(m_columns), Blank());
    auto const at = [&](int row) { return lines.begin() + (HistorySize() + row); };
    if (toHistory && top == 0 && !m_alternate) {
        // The lines above stay where they are, and the screen moves down.
        lines.insert(at(bottom + 1), std::size_t(count), blank);
        TrimHistory();
        return;
    }
    if (top > 0)
        Row(top - 1).continues = false;
    lines.erase(at(top), at(top + count));
    // HistorySize() counts from the end, which has just moved.
    lines.insert(lines.end() - (m_rows - 1 - bottom), std::size_t(count), blank);
}

void Terminal::ScrollDown(int top, int bottom, int count)
{
    count = std::min(count, bottom - top + 1);
    if (count <= 0)
        return;
    auto& lines = Current().lines;
    Line blank;
    if (!m_attributes.background.IsDefault())
        blank.cells.assign(std::size_t(m_columns), Blank());
    int const first = HistorySize();
    if (first + top > 0)
        lines[std::size_t(first + top - 1)].continues = false;
    lines.erase(lines.begin() + (first + bottom + 1 - count), lines.begin() + (first + bottom + 1));
    lines.insert(lines.begin() + (first + top), std::size_t(count), blank);
    Row(bottom).continues = false;
}

void Terminal::TrimHistory()
{
    auto& buffer = m_mainBuffer;
    while (int(buffer.lines.size()) - m_rows > m_historyLimit) {
        buffer.lines.pop_front();
        ++buffer.forgotten;
    }
}

void Terminal::SetHistorySize(int lines)
{
    m_historyLimit = std::max(0, lines);
    TrimHistory();
}

void Terminal::ClearIncludingHistory()
{
    if (m_alternate)
        return;
    auto& buffer = m_mainBuffer;
    // The prompt may take several lines.
    int first = HistorySize() + buffer.row;
    while (first > 0 && buffer.lines[std::size_t(first - 1)].continues)
        --first;
    int const cursor = HistorySize() + buffer.row - first;
    buffer.lines.erase(buffer.lines.begin(), buffer.lines.begin() + first);
    buffer.forgotten += first;
    buffer.lines.resize(std::max(buffer.lines.size(), std::size_t(m_rows)));
    buffer.row = std::min(cursor, m_rows - 1);
}

void Terminal::Erase(int row, int from, int to)
{
    from = std::clamp(from, 0, m_columns);
    to = std::clamp(to, from, m_columns);
    if (from == to)
        return;
    auto const blank = Blank();
    if (from == 0 && to == m_columns && blank == Cell {}) {
        Row(row) = {};
        return;
    }
    auto& cells = FullRow(row);
    BreakWide(cells, from);
    BreakWide(cells, to);
    std::fill(cells.begin() + from, cells.begin() + to, blank);
    if (to == m_columns)
        Row(row).continues = false;
}

void Terminal::EraseDisplay(int what)
{
    auto& buffer = Current();
    switch (what) {
    case 0:
        Erase(buffer.row, buffer.column, m_columns);
        for (int row = buffer.row + 1; row < m_rows; ++row)
            Erase(row, 0, m_columns);
        break;
    case 1:
        for (int row = 0; row < buffer.row; ++row)
            Erase(row, 0, m_columns);
        Erase(buffer.row, 0, buffer.column + 1);
        break;
    case 2:
        for (int row = 0; row < m_rows; ++row)
            Erase(row, 0, m_columns);
        break;
    case 3: {
        int const history = HistorySize();
        buffer.lines.erase(buffer.lines.begin(), buffer.lines.begin() + history);
        buffer.forgotten += history;
        break;
    }
    default:
        break;
    }
    buffer.pendingWrap = false;
}

void Terminal::EraseLine(int what)
{
    auto& buffer = Current();
    if (what == 0)
        Erase(buffer.row, buffer.column, m_columns);
    else if (what == 1)
        Erase(buffer.row, 0, buffer.column + 1);
    else if (what == 2)
        Erase(buffer.row, 0, m_columns);
    buffer.pendingWrap = false;
}

void Terminal::InsertCells(int count)
{
    auto& buffer = Current();
    auto& cells = FullRow(buffer.row);
    count = std::min(count, m_columns - buffer.column);
    BreakWide(cells, buffer.column);
    BreakWide(cells, m_columns - count);
    cells.erase(cells.end() - count, cells.end());
    cells.insert(cells.begin() + buffer.column, std::size_t(count), Blank());
}

void Terminal::DeleteCells(int count)
{
    auto& buffer = Current();
    auto& cells = FullRow(buffer.row);
    count = std::min(count, m_columns - buffer.column);
    BreakWide(cells, buffer.column);
    BreakWide(cells, buffer.column + count);
    cells.erase(cells.begin() + buffer.column, cells.begin() + buffer.column + count);
    cells.insert(cells.end(), std::size_t(count), Blank());
    Row(buffer.row).continues = false;
}

void Terminal::ResetTabs()
{
    m_tabs.assign(std::size_t(m_columns), false);
    for (int i = 8; i < m_columns; i += 8)
        m_tabs[std::size_t(i)] = true;
}

void Terminal::NextTab(int count)
{
    auto& buffer = Current();
    for (; count > 0 && buffer.column < m_columns - 1; --count) {
        do
            ++buffer.column;
        while (buffer.column < m_columns - 1 && !m_tabs[std::size_t(buffer.column)]);
    }
}

void Terminal::PreviousTab(int count)
{
    auto& buffer = Current();
    for (; count > 0 && buffer.column > 0; --count) {
        do
            --buffer.column;
        while (buffer.column > 0 && !m_tabs[std::size_t(buffer.column)]);
    }
    buffer.pendingWrap = false;
}

void Terminal::SaveCursor()
{
    auto& buffer = Current();
    buffer.saved = { buffer.row, buffer.column, buffer.pendingWrap, m_modes.origin, m_attributes, m_charsets, m_charset };
}

void Terminal::RestoreCursor()
{
    auto& buffer = Current();
    auto const& saved = buffer.saved;
    buffer.row = std::clamp(saved.row, 0, m_rows - 1);
    buffer.column = std::clamp(saved.column, 0, m_columns - 1);
    buffer.pendingWrap = saved.pendingWrap && buffer.column == m_columns - 1;
    m_modes.origin = saved.origin;
    m_attributes = saved.attributes;
    m_charsets = saved.charsets;
    m_charset = saved.charset;
}

void Terminal::SetAlternate(bool alternate)
{
    if (alternate == m_alternate)
        return;
    auto const& from = Current();
    int const row = from.row;
    int const column = from.column;
    m_alternate = alternate;
    Current().row = row;
    Current().column = column;
    Current().pendingWrap = false;
}

// Sequences

void Terminal::Escape(std::string_view intermediates, char final)
{
    if (intermediates.size() == 1) {
        static constexpr std::string_view sets = "()*+";
        if (auto const set = sets.find(intermediates[0]); set != std::string_view::npos) {
            m_charsets[set] = final;
            return;
        }
        if (intermediates[0] == '#' && final == '8') {
            // A test picture.
            for (int row = 0; row < m_rows; ++row) {
                Row(row).cells.assign(std::size_t(m_columns), Cell { 'E', {}, Cell::Width::Narrow });
                Row(row).continues = false;
            }
            m_marginTop = 0;
            m_marginBottom = m_rows - 1;
            MoveTo(0, 0);
        }
        return;
    }
    if (!intermediates.empty())
        return;
    auto& buffer = Current();
    switch (final) {
    case '7':
        SaveCursor();
        break;
    case '8':
        RestoreCursor();
        break;
    case 'D':
        buffer.pendingWrap = false;
        LineFeed();
        break;
    case 'E':
        buffer.column = 0;
        buffer.pendingWrap = false;
        LineFeed();
        break;
    case 'H':
        m_tabs[std::size_t(buffer.column)] = true;
        break;
    case 'M':
        ReverseLineFeed();
        break;
    case 'c':
        FullReset();
        break;
    case '=':
        m_modes.applicationKeypad = true;
        break;
    case '>':
        m_modes.applicationKeypad = false;
        break;
    case 'n':
        m_charset = 2;
        break;
    case 'o':
        m_charset = 3;
        break;
    default:
        break;
    }
}

void Terminal::Csi(std::string_view intermediates, Parameters const& p, char final)
{
    auto& buffer = Current();
    int const first = p.Get(0, 1);

    if (intermediates.empty()) {
        switch (final) {
        case '@':
            InsertCells(first);
            buffer.pendingWrap = false;
            return;
        case 'A':
            return MoveBy(-first, 0);
        case 'B':
        case 'e':
            return MoveBy(first, 0);
        case 'C':
        case 'a':
            return MoveBy(0, first);
        case 'D':
            return MoveBy(0, -first);
        case 'E':
            MoveBy(first, 0);
            buffer.column = 0;
            return;
        case 'F':
            MoveBy(-first, 0);
            buffer.column = 0;
            return;
        case 'G':
        case '`':
            buffer.column = std::min(first, m_columns) - 1;
            buffer.pendingWrap = false;
            return;
        case 'H':
        case 'f':
            return MoveTo(first - 1, p.Get(1, 1) - 1);
        case 'I':
            return NextTab(first);
        case 'J':
            return EraseDisplay(p.GetZero(0));
        case 'K':
            return EraseLine(p.GetZero(0));
        case 'L':
        case 'M':
            if (buffer.row < m_marginTop || buffer.row > m_marginBottom)
                return;
            if (final == 'L')
                ScrollDown(buffer.row, m_marginBottom, first);
            else
                ScrollUp(buffer.row, m_marginBottom, first, false);
            buffer.column = 0;
            buffer.pendingWrap = false;
            return;
        case 'P':
            DeleteCells(first);
            buffer.pendingWrap = false;
            return;
        case 'S':
            return ScrollUp(m_marginTop, m_marginBottom, first, true);
        case 'T':
        case '^':
            // With more numbers it is about highlighting with the mouse.
            if (p.Count() <= 1)
                ScrollDown(m_marginTop, m_marginBottom, first);
            return;
        case 'X':
            Erase(buffer.row, buffer.column, buffer.column + first);
            buffer.pendingWrap = false;
            return;
        case 'Z':
            return PreviousTab(first);
        case 'b':
            for (int i = 0; i < std::min(first, m_columns * m_rows) && m_lastPrinted; ++i)
                Print(m_lastPrinted);
            return;
        case 'c':
            if (p.GetZero(0) == 0)
                m_client.Reply("\x1b[?62;22;52c"); // a VT220 with colors and a clipboard
            return;
        case 'd':
            MoveTo(first - 1, buffer.column);
            return;
        case 'g':
            if (p.GetZero(0) == 0)
                m_tabs[std::size_t(buffer.column)] = false;
            else if (p.GetZero(0) == 3)
                m_tabs.assign(std::size_t(m_columns), false);
            return;
        case 'h':
        case 'l':
            for (std::size_t i = 0; i < p.Count(); ++i)
                SetMode(intermediates, p.At(i).number, final == 'h');
            return;
        case 'm':
            return SelectAttributes(p);
        case 'n':
            if (p.GetZero(0) == 5)
                m_client.Reply("\x1b[0n");
            else if (p.GetZero(0) == 6)
                m_client.Reply("\x1b[" + std::to_string(buffer.row - (m_modes.origin ? m_marginTop : 0) + 1) + ';' + std::to_string(buffer.column + 1) + 'R');
            return;
        case 'r': {
            int const top = first - 1;
            int const bottom = std::min(p.Get(1, m_rows), m_rows) - 1;
            if (top >= bottom)
                return;
            m_marginTop = top;
            m_marginBottom = bottom;
            return MoveTo(0, 0);
        }
        case 's':
            return SaveCursor();
        case 'u':
            return RestoreCursor();
        case 't':
            if (p.GetZero(0) == 18) {
                m_client.Reply("\x1b[8;" + std::to_string(m_rows) + ';' + std::to_string(m_columns) + 't');
            } else if (p.GetZero(0) == 22 && p.GetZero(1) != 1) {
                if (m_titleStack.size() < 16)
                    m_titleStack.push_back(m_title);
            } else if (p.GetZero(0) == 23 && p.GetZero(1) != 1 && !m_titleStack.empty()) {
                SetTitle(m_titleStack.back());
                m_titleStack.pop_back();
            }
            return;
        default:
            return;
        }
    }

    if (intermediates == "?") {
        if (final == 'h' || final == 'l') {
            for (std::size_t i = 0; i < p.Count(); ++i)
                SetMode(intermediates, p.At(i).number, final == 'h');
        } else if (final == 'J') {
            EraseDisplay(p.GetZero(0));
        } else if (final == 'K') {
            EraseLine(p.GetZero(0));
        } else if (final == 'n' && p.GetZero(0) == 6) {
            m_client.Reply("\x1b[?" + std::to_string(buffer.row + 1) + ';' + std::to_string(buffer.column + 1) + 'R');
        }
    } else if (intermediates == ">") {
        if (final == 'c')
            m_client.Reply("\x1b[>1;10;0c");
        else if (final == 'q')
            m_client.Reply("\x1bP>|Vitre32\x1b\\");
    } else if (intermediates == "!" && final == 'p') {
        SoftReset();
    } else if (intermediates == " " && final == 'q') {
        int const shape = p.GetZero(0);
        if (shape == 0) {
            m_cursorShape = {};
            m_cursorBlink = {};
        } else if (shape <= 6) {
            m_cursorShape = CursorShape((shape - 1) / 2);
            m_cursorBlink = shape % 2 == 1;
        }
    } else if ((intermediates == "?$" || intermediates == "$") && final == 'p') {
        auto const kind = intermediates.substr(0, intermediates.size() - 1);
        auto const mode = GetMode(kind, p.GetZero(0));
        m_client.Reply("\x1b[" + std::string(kind) + std::to_string(p.GetZero(0)) + ';' + (mode ? *mode ? '1' : '2' : '0') + "$y");
    }
}

void Terminal::SetMode(std::string_view intermediates, int mode, bool on)
{
    if (intermediates.empty()) {
        if (mode == 4)
            m_modes.insert = on;
        else if (mode == 20)
            m_modes.newline = on;
        return;
    }
    switch (mode) {
    case 1:
        m_modes.applicationCursor = on;
        break;
    case 5:
        m_modes.reverseScreen = on;
        break;
    case 6:
        m_modes.origin = on;
        MoveTo(0, 0);
        break;
    case 7:
        m_modes.autoWrap = on;
        break;
    case 12:
        m_cursorBlink = on;
        break;
    case 25:
        m_modes.cursorVisible = on;
        break;
    case 45:
        m_modes.reverseWrap = on;
        break;
    case 66:
        m_modes.applicationKeypad = on;
        break;
    case 47:
        SetAlternate(on);
        break;
    case 1047:
        if (!on && m_alternate)
            EraseDisplay(2);
        SetAlternate(on);
        break;
    case 1048:
        on ? SaveCursor() : RestoreCursor();
        break;
    case 1049:
        if (on) {
            if (m_alternate)
                break;
            SaveCursor();
            SetAlternate(true);
            EraseDisplay(2);
        } else if (m_alternate) {
            SetAlternate(false);
            RestoreCursor();
        }
        break;
    case 1000:
        m_modes.mouse = on ? MouseMode::Click : MouseMode::None;
        break;
    case 1002:
        m_modes.mouse = on ? MouseMode::Drag : MouseMode::None;
        break;
    case 1003:
        m_modes.mouse = on ? MouseMode::Motion : MouseMode::None;
        break;
    case 1004:
        m_modes.focusEvents = on;
        break;
    case 1006:
        m_modes.sgrMouse = on;
        break;
    case 1007:
        m_modes.alternateScroll = on;
        break;
    case 2004:
        m_modes.bracketedPaste = on;
        break;
    case 2026:
        m_modes.synchronized = on;
        break;
    default:
        break;
    }
}

std::optional<bool> Terminal::GetMode(std::string_view intermediates, int mode) const
{
    if (intermediates.empty())
        return mode == 4 ? std::optional(m_modes.insert) : mode == 20 ? std::optional(m_modes.newline) : std::nullopt;
    switch (mode) {
    case 1:
        return m_modes.applicationCursor;
    case 5:
        return m_modes.reverseScreen;
    case 6:
        return m_modes.origin;
    case 7:
        return m_modes.autoWrap;
    case 25:
        return m_modes.cursorVisible;
    case 45:
        return m_modes.reverseWrap;
    case 66:
        return m_modes.applicationKeypad;
    case 47:
    case 1047:
    case 1049:
        return m_alternate;
    case 1000:
        return m_modes.mouse == MouseMode::Click;
    case 1002:
        return m_modes.mouse == MouseMode::Drag;
    case 1003:
        return m_modes.mouse == MouseMode::Motion;
    case 1004:
        return m_modes.focusEvents;
    case 1006:
        return m_modes.sgrMouse;
    case 1007:
        return m_modes.alternateScroll;
    case 2004:
        return m_modes.bracketedPaste;
    case 2026:
        return m_modes.synchronized;
    default:
        return {};
    }
}

void Terminal::SelectAttributes(Parameters const& p)
{
    auto& a = m_attributes;
    if (p.Count() == 0) {
        auto const link = a.link;
        a = {};
        a.link = link;
        return;
    }
    // Reads the color after 38, 48 or 58, in either of the two forms.
    auto const color = [&](std::size_t& i) -> std::optional<CellColor> {
        std::size_t end = i + 1;
        while (end < p.Count() && p.At(end).isSub)
            ++end;
        if (end > i + 1) {
            auto const at = i + 1;
            auto const count = end - at;
            i = end - 1;
            if (p.At(at).number == 5 && count >= 2)
                return CellColor::Indexed(p.GetZero(at + 1));
            // Between the 2 and the red there may be the number of a color space.
            if (auto const red = at + (count >= 5 ? 2 : 1); p.At(at).number == 2 && count >= 4)
                return CellColor::Rgb(p.GetZero(red), p.GetZero(red + 1), p.GetZero(red + 2));
            return {};
        }
        if (p.GetZero(i + 1) == 5) {
            i += 2;
            return CellColor::Indexed(p.GetZero(i));
        }
        if (p.GetZero(i + 1) == 2) {
            i += 4;
            return CellColor::Rgb(p.GetZero(i - 2), p.GetZero(i - 1), p.GetZero(i));
        }
        return {};
    };

    for (std::size_t i = 0; i < p.Count(); ++i) {
        if (p.At(i).isSub)
            continue;
        int const code = std::max(0, p.At(i).number);
        switch (code) {
        case 0: {
            auto const link = a.link;
            a = {};
            a.link = link;
            break;
        }
        case 1:
            a.bold = true;
            break;
        case 2:
            a.faint = true;
            break;
        case 3:
            a.italic = true;
            break;
        case 4:
            a.underline = Underline::Single;
            if (i + 1 < p.Count() && p.At(i + 1).isSub)
                a.underline = Underline(std::clamp(p.At(i + 1).number, 0, 5));
            break;
        case 5:
        case 6:
            a.blink = true;
            break;
        case 7:
            a.inverse = true;
            break;
        case 8:
            a.concealed = true;
            break;
        case 9:
            a.strikethrough = true;
            break;
        case 21:
            a.underline = Underline::Double;
            break;
        case 22:
            a.bold = a.faint = false;
            break;
        case 23:
            a.italic = false;
            break;
        case 24:
            a.underline = Underline::None;
            break;
        case 25:
            a.blink = false;
            break;
        case 27:
            a.inverse = false;
            break;
        case 28:
            a.concealed = false;
            break;
        case 29:
            a.strikethrough = false;
            break;
        case 38:
            if (auto const c = color(i))
                a.foreground = *c;
            break;
        case 39:
            a.foreground = {};
            break;
        case 48:
            if (auto const c = color(i))
                a.background = *c;
            break;
        case 49:
            a.background = {};
            break;
        case 53:
            a.overline = true;
            break;
        case 55:
            a.overline = false;
            break;
        case 58:
            if (auto const c = color(i))
                a.underlineColor = *c;
            break;
        case 59:
            a.underlineColor = {};
            break;
        default:
            if (code >= 30 && code <= 37)
                a.foreground = CellColor::Indexed(code - 30);
            else if (code >= 40 && code <= 47)
                a.background = CellColor::Indexed(code - 40);
            else if (code >= 90 && code <= 97)
                a.foreground = CellColor::Indexed(code - 90 + 8);
            else if (code >= 100 && code <= 107)
                a.background = CellColor::Indexed(code - 100 + 8);
            break;
        }
    }
}

std::string Terminal::DescribeAttributes() const
{
    auto const& a = m_attributes;
    std::string text = "0";
    auto const add = [&](bool on, char const* code) {
        if (on)
            text += std::string(";") + code;
    };
    add(a.bold, "1");
    add(a.faint, "2");
    add(a.italic, "3");
    add(a.underline == Underline::Single, "4");
    add(a.blink, "5");
    add(a.inverse, "7");
    add(a.concealed, "8");
    add(a.strikethrough, "9");
    auto const color = [&](CellColor c, int base) {
        if (c.IsIndexed() && c.Index() < 8)
            text += ';' + std::to_string(base + c.Index());
        else if (c.IsIndexed())
            text += ';' + std::to_string(base + 8) + ";5;" + std::to_string(c.Index());
        else if (c.IsRgb())
            text += ';' + std::to_string(base + 8) + ";2;" + std::to_string(c.Rgb() >> 16) + ';' + std::to_string(c.Rgb() >> 8 & 255) + ';' + std::to_string(c.Rgb() & 255);
    };
    color(a.foreground, 30);
    color(a.background, 40);
    return text;
}

void Terminal::Dcs(std::string_view text)
{
    // Requests for the current settings; anything else is not supported.
    if (text.starts_with("$q")) {
        auto const what = text.substr(2);
        std::string answer;
        if (what == "m")
            answer = DescribeAttributes() + 'm';
        else if (what == "r")
            answer = std::to_string(m_marginTop + 1) + ';' + std::to_string(m_marginBottom + 1) + 'r';
        else if (what == " q")
            answer = std::to_string(int(m_cursorShape.value_or(CursorShape::Block)) * 2 + (m_cursorBlink.value_or(true) ? 1 : 2)) + " q";
        m_client.Reply("\x1bP" + std::string(answer.empty() ? "0" : "1") + "$r" + answer + "\x1b\\");
    } else if (text.starts_with("+q")) {
        m_client.Reply("\x1bP0+r\x1b\\");
    }
}

// Operating system commands

static std::optional<std::uint32_t> ParseColor(std::string_view text)
{
    std::string const copy(text);
    unsigned int r = 0;
    unsigned int g = 0;
    unsigned int b = 0;
    int length = 0;
    if (text.starts_with('#') && text.size() == 7 && std::sscanf(copy.c_str(), "#%2x%2x%2x%n", &r, &g, &b, &length) == 3 && length == 7)
        return r << 16 | g << 8 | b;
    if (std::sscanf(copy.c_str(), "rgb:%4x/%4x/%4x%n", &r, &g, &b, &length) != 3 || length != int(text.size()))
        return {};
    // One to four digits each, all of the same number.
    auto const digits = text.find('/') - 4;
    unsigned int const maximum = (1u << (4 * digits)) - 1;
    auto const scale = [&](unsigned int v) { return std::min(255u, v * 255 / maximum); };
    return scale(r) << 16 | scale(g) << 8 | scale(b);
}

void Terminal::OscColor(int index, std::string_view value)
{
    if (value != "?") {
        if (auto const color = ParseColor(value)) {
            m_changedColors[index] = *color;
            m_client.ColorsChanged();
        }
        return;
    }
    auto const color = ChangedColor(index).value_or(m_client.DefaultColor(index));
    char text[64];
    auto const channel = [&](int shift) { return (color >> shift & 255) * 257; };
    std::snprintf(text, sizeof(text), "rgb:%04x/%04x/%04x\x1b\\", channel(16), channel(8), channel(0));
    m_client.Reply((index < 256 ? "\x1b]4;" + std::to_string(index) : "\x1b]" + std::to_string(index - 256 + 10)) + ';' + text);
}

static std::string DecodeBase64(std::string_view text)
{
    std::string result;
    std::uint32_t bits = 0;
    int count = 0;
    for (char const c : text) {
        int const value = c >= 'A' && c <= 'Z' ? c - 'A'
            : c >= 'a' && c <= 'z'             ? c - 'a' + 26
            : c >= '0' && c <= '9'             ? c - '0' + 52
            : c == '+'                         ? 62
            : c == '/'                         ? 63
                                               : -1;
        if (value < 0)
            continue;
        bits = bits << 6 | std::uint32_t(value);
        count += 6;
        if (count >= 8) {
            count -= 8;
            result.push_back(char(bits >> count & 255));
        }
    }
    return result;
}

void Terminal::SetTitle(std::string_view text)
{
    std::string title;
    for (char const c : text.substr(0, 1024)) {
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f)
            title.push_back(c);
    }
    if (title == m_title)
        return;
    m_title = std::move(title);
    m_client.TitleSet();
}

int Terminal::LinkNumber(std::string_view url)
{
    if (url.empty() || url.size() > 4096)
        return 0;
    // Links repeat at once, or not at all.
    for (std::size_t i = m_links.size(); i > 0 && i + 64 > m_links.size(); --i) {
        if (m_links[i - 1] == url)
            return int(i);
    }
    if (m_links.size() >= 65535)
        return 0;
    m_links.emplace_back(url);
    return int(m_links.size());
}

void Terminal::Osc(std::string_view text)
{
    auto const split = text.find(';');
    auto const number = text.substr(0, split);
    auto rest = split == std::string_view::npos ? std::string_view {} : text.substr(split + 1);
    int command = 0;
    if (number.empty() || number.size() > 4)
        return;
    for (char const c : number) {
        if (c < '0' || c > '9')
            return;
        command = command * 10 + (c - '0');
    }
    // Takes the part before the next ';'.
    auto const next = [&] {
        auto const end = rest.find(';');
        auto const part = rest.substr(0, end);
        rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
        return part;
    };

    switch (command) {
    case 0:
    case 2:
        SetTitle(rest);
        break;
    case 4:
        while (!rest.empty()) {
            int const index = std::atoi(std::string(next()).c_str());
            auto const value = next();
            if (index >= 0 && index < 256)
                OscColor(index, value);
        }
        break;
    case 7:
        m_workingDirectory = rest.substr(0, 4096);
        break;
    case 8:
        next(); // an identifier, for links over several lines
        m_attributes.link = std::uint16_t(LinkNumber(rest));
        break;
    case 10:
    case 11:
    case 12:
        // More values are for the colors that follow.
        for (int index = command - 10 + 256; index <= CursorColor && !rest.empty(); ++index)
            OscColor(index, next());
        break;
    case 52:
        next();
        // Reading it is refused: the user may have copied a password.
        if (rest != "?")
            m_client.SetClipboard(DecodeBase64(rest));
        break;
    case 104:
        if (rest.empty())
            std::erase_if(m_changedColors, [](auto const& entry) { return entry.first < 256; });
        while (!rest.empty())
            m_changedColors.erase(std::atoi(std::string(next()).c_str()));
        m_client.ColorsChanged();
        break;
    case 110:
    case 111:
    case 112:
        m_changedColors.erase(command - 110 + 256);
        m_client.ColorsChanged();
        break;
    default:
        break;
    }
}

// Resetting and resizing

void Terminal::SoftReset()
{
    bool const mouse = m_modes.sgrMouse;
    auto const mode = m_modes.mouse;
    m_modes = {};
    m_modes.sgrMouse = mouse;
    m_modes.mouse = mode;
    m_attributes = {};
    m_charsets = { 'B', 'B', 'B', 'B' };
    m_charset = 0;
    m_marginTop = 0;
    m_marginBottom = m_rows - 1;
    m_cursorShape = {};
    m_cursorBlink = {};
    Current().saved = {};
}

void Terminal::FullReset()
{
    SetAlternate(false);
    SoftReset();
    m_modes = {};
    EraseDisplay(2);
    EraseDisplay(3);
    MoveTo(0, 0);
    ResetTabs();
    m_lastPrinted = 0;
    m_titleStack.clear();
    if (!m_changedColors.empty()) {
        m_changedColors.clear();
        m_client.ColorsChanged();
    }
}

static bool IsBlank(Line const& line)
{
    return std::all_of(line.cells.begin(), line.cells.end(), [](auto const& cell) { return cell == Cell {}; });
}

void Terminal::ResizeMain(int columns, int rows)
{
    auto& buffer = m_mainBuffer;
    auto& lines = buffer.lines;
    int cursorLine = int(lines.size()) - m_rows + buffer.row;
    int cursorColumn = buffer.column;
    // What is below the text only fills the screen.
    while (int(lines.size()) > cursorLine + 1 && IsBlank(lines.back()))
        lines.pop_back();

    if (columns != m_columns) {
        std::deque<Line> result;
        for (std::size_t i = 0; i < lines.size();) {
            // Put together what was one line before it was too long.
            std::vector<Cell> text;
            int cursorAt = -1;
            for (bool more = true; more; ++i) {
                auto& line = lines[i];
                if (int(i) == cursorLine)
                    cursorAt = int(text.size()) + cursorColumn;
                more = line.continues && i + 1 < lines.size();
                text.insert(text.end(), line.cells.begin(), line.cells.end());
            }
            while (!text.empty() && text.back() == Cell {})
                text.pop_back();
            // And take it apart again.
            std::size_t at = 0;
            do {
                auto end = std::min(at + std::size_t(columns), text.size());
                if (end < text.size() && end - at > 1 && text[end].width == Cell::Width::Tail)
                    --end;
                bool const last = end == text.size();
                if (cursorAt >= int(at) && (last || cursorAt < int(end))) {
                    cursorLine = -1 - int(result.size()); // marks it as done
                    cursorColumn = std::min(cursorAt - int(at), columns - 1);
                }
                result.push_back({ { text.begin() + std::ptrdiff_t(at), text.begin() + std::ptrdiff_t(end) }, !last });
                at = end;
            } while (at < text.size());
        }
        if (cursorLine < 0)
            cursorLine = -1 - cursorLine;
        lines = std::move(result);
    }

    // The cursor must stay on the screen, even if text below it is lost.
    while (int(lines.size()) - rows > cursorLine)
        lines.pop_back();
    if (int(lines.size()) < rows)
        lines.resize(std::size_t(rows));
    buffer.row = cursorLine - (int(lines.size()) - rows);
    buffer.column = std::min(cursorColumn, columns - 1);
    buffer.pendingWrap = false;
}

void Terminal::ResizeAlternate(int columns, int rows)
{
    // Programs that use it draw it again.
    auto& buffer = m_alternateBuffer;
    while (int(buffer.lines.size()) > rows) {
        if (buffer.row >= rows) {
            buffer.lines.pop_front();
            --buffer.row;
        } else {
            buffer.lines.pop_back();
        }
    }
    buffer.lines.resize(std::size_t(rows));
    for (auto& line : buffer.lines) {
        if (int(line.cells.size()) > columns)
            line.cells.resize(std::size_t(columns));
        if (!line.cells.empty() && line.cells.back().width == Cell::Width::Wide)
            line.cells.back() = {};
        line.continues = false;
    }
    buffer.column = std::min(buffer.column, columns - 1);
    buffer.pendingWrap = false;
}

void Terminal::Resize(int columns, int rows)
{
    columns = std::clamp(columns, 1, s_maximumSize);
    rows = std::clamp(rows, 1, s_maximumSize);
    if (columns == m_columns && rows == m_rows)
        return;
    ResizeMain(columns, rows);
    ResizeAlternate(columns, rows);
    if (columns != m_columns) {
        auto const old = std::size_t(m_columns);
        m_tabs.resize(std::size_t(columns), false);
        for (std::size_t i = (old + 7) / 8 * 8; i < m_tabs.size(); i += 8)
            m_tabs[i] = i > 0;
    }
    m_columns = columns;
    m_rows = rows;
    m_marginTop = 0;
    m_marginBottom = rows - 1;
    TrimHistory();
}

// Text

static void Append(std::string& out, char32_t c)
{
    if (c < 0x80) {
        out.push_back(char(c));
    } else if (c < 0x800) {
        out.push_back(char(0xc0 | c >> 6));
        out.push_back(char(0x80 | (c & 0x3f)));
    } else if (c < 0x10000) {
        out.push_back(char(0xe0 | c >> 12));
        out.push_back(char(0x80 | (c >> 6 & 0x3f)));
        out.push_back(char(0x80 | (c & 0x3f)));
    } else {
        out.push_back(char(0xf0 | c >> 18));
        out.push_back(char(0x80 | (c >> 12 & 0x3f)));
        out.push_back(char(0x80 | (c >> 6 & 0x3f)));
        out.push_back(char(0x80 | (c & 0x3f)));
    }
}

std::string Terminal::TextBetween(Position from, Position to, bool rectangle) const
{
    if (!rectangle && to < from)
        std::swap(from, to);
    int const left = std::min(from.column, to.column);
    int const right = std::max(from.column, to.column);
    int const firstLine = std::clamp(std::min(from.line, to.line), 0, LineCount() - 1);
    int const lastLine = std::clamp(std::max(from.line, to.line), 0, LineCount() - 1);
    std::string text;
    for (int i = firstLine; i <= lastLine; ++i) {
        auto const& line = LineAt(i);
        int const size = int(line.cells.size());
        int const begin = rectangle ? left : i == from.line ? from.column : 0;
        int const end = std::min(size, (rectangle ? right : i == to.line ? to.column : m_columns) + 1);
        std::string part;
        for (int column = std::max(0, begin); column < end; ++column) {
            for (char32_t const c : TextOf(line.cells[std::size_t(column)]))
                Append(part, c);
        }
        bool const joined = !rectangle && line.continues && i != lastLine;
        if (!joined && (rectangle || end == size || i != to.line)) {
            while (!part.empty() && part.back() == ' ')
                part.pop_back();
        }
        text += part;
        if (!joined && i != lastLine)
            text.push_back('\n');
    }
    return text;
}

std::pair<Position, Position> Terminal::LogicalLineAt(Position position) const
{
    int first = std::clamp(position.line, 0, LineCount() - 1);
    int last = first;
    while (first > 0 && LineAt(first - 1).continues)
        --first;
    while (last < LineCount() - 1 && LineAt(last).continues)
        ++last;
    return { { first, 0 }, { last, m_columns - 1 } };
}

std::pair<Position, Position> Terminal::WordAt(Position position) const
{
    auto const cellAt = [&](Position p) {
        auto const& cells = LineAt(p.line).cells;
        return p.column < int(cells.size()) ? cells[std::size_t(p.column)] : Cell {};
    };
    enum Class { Space, Word, Other };
    auto const classOf = [&](Position p) {
        auto const cell = cellAt(p);
        if (cell.width == Cell::Width::Tail)
            return Word;
        char32_t const c = cell.character;
        if (c == ' ' || c == 0)
            return Space;
        // Paths and addresses count as one word.
        static constexpr std::u32string_view joined = U"-_./~:@%+#?&=,";
        bool const word = c >= 0x80 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || joined.find(c) != std::u32string_view::npos;
        return word ? Word : Other;
    };
    position.line = std::clamp(position.line, 0, LineCount() - 1);
    position.column = std::clamp(position.column, 0, m_columns - 1);
    auto const kind = classOf(position);
    auto start = position;
    auto end = position;
    if (kind == Other)
        return { start, end };
    for (;;) {
        Position previous { start.line, start.column - 1 };
        if (previous.column < 0) {
            if (start.line == 0 || !LineAt(start.line - 1).continues)
                break;
            previous = { start.line - 1, int(LineAt(start.line - 1).cells.size()) - 1 };
        }
        if (previous.column < 0 || classOf(previous) != kind)
            break;
        start = previous;
    }
    for (;;) {
        Position next { end.line, end.column + 1 };
        bool const continues = LineAt(end.line).continues && end.line + 1 < LineCount();
        if (next.column >= (continues ? int(LineAt(end.line).cells.size()) : m_columns)) {
            if (!continues)
                break;
            next = { end.line + 1, 0 };
        }
        if (classOf(next) != kind)
            break;
        end = next;
    }
    return { start, end };
}

std::optional<std::pair<Position, Position>> Terminal::Find(std::u32string_view needle, Position from, bool forward, bool caseSensitive, bool wrap) const
{
    auto const fold = [&](char32_t c) {
        if (caseSensitive)
            return c;
        return c < 0x80 ? (c >= 'A' && c <= 'Z' ? char32_t(c + 32) : c) : char32_t(std::towlower(wint_t(c)));
    };
    std::u32string wanted;
    for (char32_t const c : needle)
        wanted.push_back(fold(c));
    if (wanted.empty())
        return {};

    std::optional<std::pair<Position, Position>> first;
    std::optional<std::pair<Position, Position>> last;
    std::optional<std::pair<Position, Position>> before;
    for (int i = 0; i < LineCount();) {
        std::u32string text;
        std::vector<Position> positions;
        for (bool more = true; more; ++i) {
            auto const& line = LineAt(i);
            for (int column = 0; column < int(line.cells.size()); ++column) {
                for (char32_t const c : TextOf(line.cells[std::size_t(column)])) {
                    text.push_back(fold(c));
                    positions.push_back({ i, column });
                }
            }
            more = line.continues && i + 1 < LineCount();
        }
        for (auto at = text.find(wanted); at != std::u32string::npos; at = text.find(wanted, at + 1)) {
            std::pair const match(positions[at], positions[at + wanted.size() - 1]);
            if (forward && match.first > from)
                return match;
            if (match.first < from)
                before = match;
            if (!first)
                first = match;
            last = match;
        }
    }
    if (!forward && before)
        return before;
    return wrap ? forward ? first : last : std::nullopt;
}

}

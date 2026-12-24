// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Parser.h"

#include <array>
#include <compare>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Vitre32::VT {

// The default color, one of the 256 numbered ones, or an RGB value.
class CellColor {
public:
    CellColor() = default;
    static CellColor Indexed(int index) { return CellColor(1u << 24 | std::uint32_t(index & 255)); }
    static CellColor Rgb(int r, int g, int b) { return CellColor(2u << 24 | std::uint32_t(r & 255) << 16 | std::uint32_t(g & 255) << 8 | std::uint32_t(b & 255)); }

    bool IsDefault() const { return m_value == 0; }
    bool IsIndexed() const { return m_value >> 24 == 1; }
    bool IsRgb() const { return m_value >> 24 == 2; }
    int Index() const { return int(m_value & 255); }
    std::uint32_t Rgb() const { return m_value & 0xffffff; }
    bool operator==(CellColor const&) const = default;

private:
    explicit CellColor(std::uint32_t value)
        : m_value(value)
    {
    }
    std::uint32_t m_value { 0 };
};

enum class Underline : std::uint8_t { None, Single, Double, Curly, Dotted, Dashed };

struct Attributes {
    CellColor foreground;
    CellColor background;
    CellColor underlineColor;
    std::uint16_t link { 0 }; // see Terminal::Link()
    Underline underline { Underline::None };
    bool bold : 1 { false };
    bool faint : 1 { false };
    bool italic : 1 { false };
    bool blink : 1 { false };
    bool inverse : 1 { false };
    bool concealed : 1 { false };
    bool strikethrough : 1 { false };
    bool overline : 1 { false };
    bool operator==(Attributes const&) const = default;
};

struct Cell {
    // A character, or a number that Terminal::TextOf() turns into several.
    char32_t character { ' ' };
    Attributes attributes;
    // A wide character fills two cells, and the second one is empty.
    enum class Width : std::uint8_t { Narrow, Wide, Tail } width { Width::Narrow };
    bool operator==(Cell const&) const = default;
};

struct Line {
    std::vector<Cell> cells; // may be shorter than the terminal is wide
    bool continues { false }; // the text goes on in the next line
};

struct Position {
    int line { 0 }; // counted from the oldest line in the history
    int column { 0 };
    auto operator<=>(Position const&) const = default;
};

enum class CursorShape { Block, Underline, Bar };
enum class MouseMode { None, Click, Drag, Motion };

// The screen of a terminal, close to what xterm does.
class Terminal final : private Parser::Handler {
public:
    // What the program asks of the world around it.
    class Client {
    public:
        virtual ~Client() = default;
        virtual void Reply(std::string_view) = 0; // to the program's input
        virtual void Bell() { }
        virtual void TitleSet() { }
        virtual void SetClipboard(std::string_view) { }
        virtual void ColorsChanged() { }
        // The user's colors: 0 to 255, then the text, the background and the cursor.
        virtual std::uint32_t DefaultColor(int) { return 0; }
    };
    static constexpr int TextColor = 256;
    static constexpr int BackgroundColor = 257;
    static constexpr int CursorColor = 258;

    Terminal(Client&, int columns, int rows);

    void Feed(std::string_view data) { m_parser.Feed(data); }
    void Resize(int columns, int rows);
    void SetHistorySize(int lines);
    // Forgets the history and moves the cursor's line to the top.
    void ClearIncludingHistory();

    int Columns() const { return m_columns; }
    int Rows() const { return m_rows; }
    // The history, and then the screen.
    int LineCount() const { return int(Current().lines.size()); }
    int HistorySize() const { return LineCount() - m_rows; }
    Line const& LineAt(int index) const { return Current().lines[std::size_t(index)]; }
    // How many lines have left the history so far. A Position that is to stay
    // with its text must move up as this grows.
    std::int64_t LinesForgotten() const { return Current().forgotten; }

    Position Cursor() const { return { HistorySize() + Current().row, Current().column }; }
    bool IsCursorVisible() const { return m_modes.cursorVisible; }
    // Unless the program chose, the user's preference counts.
    std::optional<CursorShape> ChosenCursorShape() const { return m_cursorShape; }
    std::optional<bool> ChosenCursorBlink() const { return m_cursorBlink; }
    // Between two of these, the program is still drawing.
    bool IsDrawing() const { return m_modes.synchronized; }

    std::string const& Title() const { return m_title; }
    std::string const& WorkingDirectory() const { return m_workingDirectory; } // as a URL
    std::string const& Link(int number) const;
    std::u32string TextOf(Cell const&) const;
    // What the program changed a color to.
    std::optional<std::uint32_t> ChangedColor(int index) const;

    bool IsAlternateScreen() const { return m_alternate; }
    MouseMode Mouse() const { return m_modes.mouse; }
    bool WantsFocusEvents() const { return m_modes.focusEvents; }
    bool HasApplicationCursorKeys() const { return m_modes.applicationCursor; }
    bool HasApplicationKeypad() const { return m_modes.applicationKeypad; }
    bool SendsNewline() const { return m_modes.newline; }
    bool HasSgrMouse() const { return m_modes.sgrMouse; }
    bool ScrollsWithArrows() const { return m_alternate && m_modes.alternateScroll; }
    bool HasBracketedPaste() const { return m_modes.bracketedPaste; }
    bool IsReversed() const { return m_modes.reverseScreen; }

    // Text for the clipboard. The end is included.
    std::string TextBetween(Position from, Position to, bool rectangle = false) const;
    std::pair<Position, Position> WordAt(Position) const;
    std::pair<Position, Position> LogicalLineAt(Position) const;
    // Searches from a position on, not including it. Goes around at the end.
    std::optional<std::pair<Position, Position>> Find(std::u32string_view, Position from, bool forward, bool caseSensitive, bool wrap) const;

private:
    struct SavedCursor {
        int row { 0 };
        int column { 0 };
        bool pendingWrap { false };
        bool origin { false };
        Attributes attributes;
        std::array<char, 4> charsets { 'B', 'B', 'B', 'B' };
        int charset { 0 };
    };
    struct Buffer {
        std::deque<Line> lines;
        std::int64_t forgotten { 0 };
        int row { 0 };
        int column { 0 };
        bool pendingWrap { false }; // the last column was filled
        SavedCursor saved;
    };
    struct Modes {
        bool applicationCursor { false };
        bool applicationKeypad { false };
        bool reverseScreen { false };
        bool origin { false };
        bool autoWrap { true };
        bool reverseWrap { false };
        bool cursorVisible { true };
        bool insert { false };
        bool newline { false };
        bool focusEvents { false };
        bool sgrMouse { false };
        bool alternateScroll { true };
        bool bracketedPaste { false };
        bool synchronized { false };
        MouseMode mouse { MouseMode::None };
    };

    // From the parser
    void Print(char32_t) override;
    void Control(char) override;
    void Escape(std::string_view intermediates, char final) override;
    void Csi(std::string_view intermediates, Parameters const&, char final) override;
    void Osc(std::string_view) override;
    void Dcs(std::string_view) override;

    Buffer& Current() { return m_alternate ? m_alternateBuffer : m_mainBuffer; }
    Buffer const& Current() const { return m_alternate ? m_alternateBuffer : m_mainBuffer; }
    Line& Row(int row) { return Current().lines[std::size_t(HistorySize() + row)]; }
    std::vector<Cell>& FullRow(int row); // with a cell for each column
    Cell Blank() const;

    void MoveTo(int row, int column); // relative to the margins in origin mode
    void MoveBy(int rows, int columns);
    void LineFeed();
    void ReverseLineFeed();
    void ScrollUp(int top, int bottom, int count, bool toHistory);
    void ScrollDown(int top, int bottom, int count);
    void Erase(int row, int from, int to); // up to but not including `to`
    void EraseDisplay(int what);
    void EraseLine(int what);
    void InsertCells(int count);
    void DeleteCells(int count);
    void BreakWide(std::vector<Cell>&, int column); // before one half is overwritten
    void NextTab(int count);
    void PreviousTab(int count);
    void ResetTabs();
    void SaveCursor();
    void RestoreCursor();
    void SetAlternate(bool);
    void SetMode(std::string_view intermediates, int mode, bool);
    std::optional<bool> GetMode(std::string_view intermediates, int mode) const;
    void SelectAttributes(Parameters const&);
    void SoftReset();
    void FullReset();
    void TrimHistory();
    void ResizeMain(int columns, int rows);
    void ResizeAlternate(int columns, int rows);
    void SetTitle(std::string_view);
    void OscColor(int command, std::string_view);
    int LinkNumber(std::string_view url);
    std::string DescribeAttributes() const;

    Client& m_client;
    Parser m_parser;
    int m_columns;
    int m_rows;
    int m_historyLimit { 1024 };
    Buffer m_mainBuffer;
    Buffer m_alternateBuffer;
    bool m_alternate { false };
    int m_marginTop { 0 };
    int m_marginBottom; // included
    std::vector<bool> m_tabs;
    Modes m_modes;
    Attributes m_attributes;
    std::array<char, 4> m_charsets { 'B', 'B', 'B', 'B' };
    int m_charset { 0 };
    char32_t m_lastPrinted { 0 };
    std::optional<CursorShape> m_cursorShape;
    std::optional<bool> m_cursorBlink;
    std::string m_title;
    std::vector<std::string> m_titleStack;
    std::string m_workingDirectory;
    std::vector<std::string> m_links; // number 1 comes first
    std::vector<std::u32string> m_clusters;
    std::map<std::u32string, char32_t> m_clusterNumbers;
    std::map<int, std::uint32_t> m_changedColors;
};

}

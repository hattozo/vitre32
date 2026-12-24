// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitre32VT/CharacterWidth.h>
#include <LibVitre32VT/Input.h>
#include <LibVitre32VT/Terminal.h>

#include <random>
#include <utility>

using namespace Vitre32::VT;

namespace {

struct Screen final : Terminal::Client {
    std::string replies;
    std::string clipboard;
    int bells { 0 };
    int titles { 0 };
    Terminal terminal;

    Screen(int columns = 10, int rows = 4)
        : terminal(*this, columns, rows)
    {
    }
    void Reply(std::string_view text) override { replies += text; }
    void Bell() override { ++bells; }
    void TitleSet() override { ++titles; }
    void SetClipboard(std::string_view text) override { clipboard = text; }
    std::uint32_t DefaultColor(int index) override { return index == Terminal::BackgroundColor ? 0x102030 : 0; }

    // The screen's rows, without the spaces at their ends.
    std::string Text() const
    {
        std::string text;
        for (int row = 0; row < terminal.Rows(); ++row) {
            int const line = terminal.HistorySize() + row;
            text += terminal.TextBetween({ line, 0 }, { line, terminal.Columns() - 1 }) + '|';
        }
        return text;
    }
    std::string History() const
    {
        std::string text;
        for (int line = 0; line < terminal.HistorySize(); ++line)
            text += terminal.TextBetween({ line, 0 }, { line, terminal.Columns() - 1 }) + '|';
        return text;
    }
    bool CursorIs(int row, int column) const { return terminal.Cursor() == Position { terminal.HistorySize() + row, column }; }
    Attributes At(int row, int column) const { return terminal.LineAt(terminal.HistorySize() + row).cells.at(std::size_t(column)).attributes; }
    std::string Take() { return std::exchange(replies, {}); }
};

}

TEST(PrintsAndWraps)
{
    Screen s;
    s.terminal.Feed("hello\r\nworld");
    CHECK(s.Text() == "hello|world|||");
    CHECK(s.CursorIs(1, 5));
    s.terminal.Feed("\r\n0123456789");
    // The cursor waits at the end, so that a line of full width is one line.
    CHECK(s.CursorIs(2, 9));
    s.terminal.Feed("\r\nx");
    CHECK(s.Text() == "hello|world|0123456789|x|");
    s.terminal.Feed("\r\nabcdefghijkl");
    CHECK(s.Text() == "0123456789|x|abcdefghij|kl|");
    CHECK(s.History() == "hello|world|");
}

TEST(DecodesUtf8)
{
    Screen s;
    s.terminal.Feed("\xc3");
    s.terminal.Feed("\xa9\xe2\x82\xac"); // split over two reads
    CHECK(s.Text() == "\xc3\xa9\xe2\x82\xac||||");
    // Overlong, a surrogate, and a sequence that is cut short.
    Screen bad;
    bad.terminal.Feed("\xc0\xaf\xed\xa0\x80\xe2\x82z");
    CHECK(bad.Text() == "\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbdz||||");
}

TEST(WideAndCombiningCharacters)
{
    CHECK(CharacterWidth(U'a') == 1 && CharacterWidth(U'漢') == 2 && CharacterWidth(0x301) == 0 && CharacterWidth(0x1f600) == 2 && CharacterWidth(U'─') == 1);
    Screen s;
    s.terminal.Feed("漢字e\xcc\x81x");
    CHECK(s.CursorIs(0, 6));
    CHECK(s.Text() == "漢字e\xcc\x81x||||");
    // Overwriting half of one removes the other half.
    s.terminal.Feed("\x1b[2G!");
    CHECK(s.Text() == " !字e\xcc\x81x||||");
    // It does not fit at the end of a line, and leaves no space in the text.
    Screen w;
    w.terminal.Feed("123456789漢");
    CHECK(w.Text() == "123456789|漢|||");
    CHECK(w.terminal.TextBetween({ 0, 0 }, { 1, 9 }) == "123456789漢");
    Screen tiny(1, 2);
    tiny.terminal.Feed("漢a\xcc\x81漢");
    tiny.terminal.Resize(3, 1);
}

TEST(MovesTheCursor)
{
    Screen s;
    s.terminal.Feed("\x1b[3;4Hx\x1b[Ay\x1b[2Dz\x1b[99;99He\x1b[1;1Ha");
    CHECK(s.Text() == "a|   zy|   x|         e|");
    s.terminal.Feed("\x1b[5C\x1b[B\x1b[G");
    CHECK(s.CursorIs(1, 0));
    s.terminal.Feed("\t");
    CHECK(s.CursorIs(1, 8));
    s.terminal.Feed("\x1b[Z\x1b[3G\x1bH\r\t");
    CHECK(s.CursorIs(1, 2));
    s.terminal.Feed("\x1b" "7\x1b[4;4H\x1b" "8");
    CHECK(s.CursorIs(1, 2));
    s.terminal.Feed("\x1b[6n\x1b[5n");
    CHECK(s.replies == "\x1b[2;3R\x1b[0n");
}

TEST(ErasesAndEdits)
{
    Screen s;
    s.terminal.Feed("abcdef\r\nghijkl\r\nmnopqr\x1b[2;3H\x1b[K");
    CHECK(s.Text() == "abcdef|gh|mnopqr||");
    s.terminal.Feed("\x1b[1J");
    CHECK(s.Text() == "||mnopqr||");
    s.terminal.Feed("\x1b[3;2H\x1b[2P");
    CHECK(s.Text() == "||mpqr||");
    s.terminal.Feed("\x1b[2@");
    CHECK(s.Text() == "||m  pqr||");
    s.terminal.Feed("\x1b[4hXY\x1b[4l\x1b[2X");
    CHECK(s.Text() == "||mXY  pqr||");
    s.terminal.Feed("\x1b[1;1H\x1b[L1\x1b[2;1H\x1b[M");
    CHECK(s.Text().starts_with("1||mXY"));
    s.terminal.Feed("\x1b[2J");
    CHECK(s.Text() == "||||");
    // Erased cells take the background color.
    s.terminal.Feed("\x1b[44m\x1b[1;1H\x1b[K");
    CHECK(s.At(0, 9).background == CellColor::Indexed(4));
}

TEST(ScrollRegions)
{
    Screen s;
    s.terminal.Feed("1\r\n2\r\n3\r\n4\x1b[2;3r\x1b[3;1H\n");
    CHECK(s.Text() == "1|3||4|");
    CHECK(s.terminal.HistorySize() == 0);
    s.terminal.Feed("\x1b[2;1H\x1bM");
    CHECK(s.Text() == "1||3|4|");
    // Origin mode counts from the region's top.
    s.terminal.Feed("\x1b[?6h\x1b[1;1Hx\x1b[9;1Hy\x1b[?6l");
    CHECK(s.Text() == "1|x|y|4|");
    // A region at the top fills the history, like the whole screen.
    s.terminal.Feed("\x1b[1;3r\x1b[3;1H\n");
    CHECK(s.Text() == "x|y||4|");
    CHECK(s.History() == "1|");
    s.terminal.Feed("\x1b[r\x1b[2S");
    CHECK(s.History() == "1|x|y|");
    s.terminal.Feed("\x1b[T");
    CHECK(s.Text() == "||4||");
}

TEST(TextAttributes)
{
    Screen s(20);
    s.terminal.Feed("\x1b[1;3;4;31;42mA\x1b[0mB\x1b[38;5;200;48;2;1;2;3mC\x1b[38:2::10:20:30;58:5:9;4:3mD\x1b[22;39;49;24mE\x1b[97;7;9mF");
    auto a = s.At(0, 0);
    CHECK(a.bold && a.italic && a.underline == Underline::Single && a.foreground == CellColor::Indexed(1) && a.background == CellColor::Indexed(2));
    CHECK(s.At(0, 1) == Attributes {});
    a = s.At(0, 2);
    CHECK(a.foreground == CellColor::Indexed(200) && a.background == CellColor::Rgb(1, 2, 3));
    a = s.At(0, 3);
    CHECK(a.foreground == CellColor::Rgb(10, 20, 30) && a.underlineColor == CellColor::Indexed(9) && a.underline == Underline::Curly);
    a = s.At(0, 4);
    CHECK(a.foreground.IsDefault() && a.background.IsDefault() && a.underline == Underline::None);
    a = s.At(0, 5);
    CHECK(a.foreground == CellColor::Indexed(15) && a.inverse && a.strikethrough);
    s.terminal.Feed("\x1b[0;1;31m\x1bP$qm\x1b\\");
    CHECK(s.replies == "\x1bP1$r0;1;31m\x1b\\");
}

TEST(AlternateScreen)
{
    Screen s;
    s.terminal.Feed("one\r\ntwo\x1b[?1049h\x1b[Hfull");
    CHECK(s.terminal.IsAlternateScreen());
    CHECK(s.Text() == "full||||");
    s.terminal.Feed("\n\n\n\n\n\n");
    CHECK(s.terminal.HistorySize() == 0);
    s.terminal.Feed("\x1b[?1049l");
    CHECK(s.Text() == "one|two|||");
    CHECK(s.CursorIs(1, 3));
}

TEST(LineDrawing)
{
    Screen s;
    s.terminal.Feed("\x1b(0lqk\x1b(Bq\x0eq\x0f");
    CHECK(s.Text() == "┌─┐qq||||");
    s.terminal.Feed("\r\n\x1b)0\x0ex\x0fx");
    CHECK(s.Text() == "┌─┐qq|│x|||");
}

TEST(TitlesLinksAndClipboard)
{
    Screen s;
    s.terminal.Feed("\x1b]2;Hello\x07\x1b]0;World\x1b\\");
    CHECK(s.terminal.Title() == "World" && s.titles == 2);
    s.terminal.Feed("\x1b[22;0t\x1b]2;vim\x07\x1b[23;0t");
    CHECK(s.terminal.Title() == "World");
    s.terminal.Feed("\x1b]8;;https://example.org\x1b\\link\x1b]8;;\x1b\\ no");
    CHECK(s.terminal.Link(s.At(0, 0).link) == "https://example.org");
    CHECK(s.At(0, 5).link == 0);
    s.terminal.Feed("\x1b]52;c;aGVsbG8=\x07");
    CHECK(s.clipboard == "hello");
    s.terminal.Feed("\x1b]52;c;?\x07"); // no reading
    CHECK(s.replies.empty());
    s.terminal.Feed("\x1b]11;?\x07");
    CHECK(s.Take() == "\x1b]11;rgb:1010/2020/3030\x1b\\");
    s.terminal.Feed("\x1b]4;1;#ff8000;2;rgb:f/0/0\x07");
    CHECK(s.terminal.ChangedColor(1) == 0xff8000u && s.terminal.ChangedColor(2) == 0xff0000u);
    s.terminal.Feed("\x1b]104;1\x07");
    CHECK(!s.terminal.ChangedColor(1) && s.terminal.ChangedColor(2));
}

TEST(AnswersQuestions)
{
    Screen s;
    s.terminal.Feed("\x1b[c");
    CHECK(s.Take().starts_with("\x1b[?62"));
    s.terminal.Feed("\x1b[?2004h\x1b[?2004$p\x1b[?7$p\x1b[?9999$p");
    CHECK(s.Take() == "\x1b[?2004;1$y\x1b[?7;1$y\x1b[?9999;0$y");
    s.terminal.Feed("\x1b[18t");
    CHECK(s.Take() == "\x1b[8;4;10t");
}

TEST(HistoryIsLimited)
{
    Screen s;
    s.terminal.SetHistorySize(3);
    for (int i = 0; i < 20; ++i)
        s.terminal.Feed(std::to_string(i) + "\r\n");
    CHECK(s.History() == "14|15|16|");
    CHECK(s.Text() == "17|18|19||");
    CHECK(s.terminal.LinesForgotten() == 14);
    s.terminal.Feed("prompt");
    s.terminal.ClearIncludingHistory();
    CHECK(s.terminal.HistorySize() == 0 && s.Text() == "prompt||||");
    CHECK(s.CursorIs(0, 6));
}

TEST(ReflowsWhenResized)
{
    Screen s(10, 3);
    s.terminal.Feed("abcdefghijklmno\r\nshort\r\n$ ");
    CHECK(s.History() == "abcdefghij|");
    s.terminal.Resize(20, 3);
    CHECK(s.Text() == "abcdefghijklmno|short|$|");
    CHECK(s.CursorIs(2, 2));
    s.terminal.Resize(5, 3);
    CHECK(s.History() + s.Text() == "abcde|fghij|klmno|short|$|");
    CHECK(s.CursorIs(2, 2));
    s.terminal.Resize(10, 5);
    CHECK(s.Text() == "abcdefghij|klmno|short|$||");
    CHECK(s.CursorIs(3, 2));
    // With text only at the top, a lower screen loses nothing.
    Screen t(10, 6);
    t.terminal.Feed("a\r\nb");
    t.terminal.Resize(10, 3);
    CHECK(t.Text() == "a|b||" && t.terminal.HistorySize() == 0);
    CHECK(t.CursorIs(1, 1));
}

TEST(CopiesText)
{
    Screen s;
    s.terminal.Feed("one two\r\nabcdefghijkl\r\nx  ");
    CHECK(s.terminal.TextBetween({ 0, 4 }, { 1, 1 }) == "two\nab");
    CHECK(s.terminal.TextBetween({ 1, 8 }, { 2, 1 }) == "ijkl"); // one long line
    CHECK(s.terminal.TextBetween({ 0, 0 }, { 1, 1 }, true) == "on\nab");
    auto const word = s.terminal.WordAt({ 2, 0 });
    CHECK(word.first == (Position { 1, 0 }) && word.second == (Position { 2, 1 }));
    auto const line = s.terminal.LogicalLineAt({ 1, 5 });
    CHECK(line.first == (Position { 1, 0 }) && line.second == (Position { 2, 9 }));
}

TEST(FindsText)
{
    Screen s;
    s.terminal.Feed("one ONE\r\nabcdefghijonexy");
    auto match = s.terminal.Find(U"one", { 0, 0 }, true, false, true);
    CHECK(match && match->first == (Position { 0, 4 }));
    match = s.terminal.Find(U"one", { 0, 0 }, true, true, true);
    CHECK(match && match->first == (Position { 2, 0 }) && match->second == (Position { 2, 2 }));
    match = s.terminal.Find(U"ijon", { 0, 0 }, true, true, true); // over the edge
    CHECK(match && match->first == (Position { 1, 8 }) && match->second == (Position { 2, 1 }));
    CHECK(!s.terminal.Find(U"one", { 2, 0 }, true, false, false));
    match = s.terminal.Find(U"one", { 2, 0 }, false, false, false);
    CHECK(match && match->first == (Position { 0, 4 }));
}

TEST(EncodesKeys)
{
    Screen s;
    CHECK(EncodeKey(s.terminal, Key::Up, {}) == "\x1b[A");
    CHECK(EncodeKey(s.terminal, Key::Up, { .control = true }) == "\x1b[1;5A");
    CHECK(EncodeKey(s.terminal, Key::Delete, { .shift = true }) == "\x1b[3;2~");
    CHECK(EncodeKey(s.terminal, Key::F1, {}) == "\x1bOP" && EncodeKey(s.terminal, Key::F5, {}) == "\x1b[15~" && EncodeKey(s.terminal, Key::F12, {}) == "\x1b[24~");
    CHECK(EncodeKey(s.terminal, Key::Backspace, {}) == "\x7f" && EncodeKey(s.terminal, Key::Tab, { .shift = true }) == "\x1b[Z");
    s.terminal.Feed("\x1b[?1h");
    CHECK(EncodeKey(s.terminal, Key::Up, {}) == "\x1bOA");
    CHECK(EncodeText("c", { .control = true }) == "\x03" && EncodeText("x", { .alt = true }) == "\x1bx");
    CHECK(EncodeText(" ", { .control = true }) == std::string(1, '\0') && EncodeText("é", {}) == "é");
}

TEST(EncodesMouseAndPaste)
{
    Screen s;
    CHECK(EncodeMouse(s.terminal, MouseButton::Left, MouseAction::Press, 1, 2, {}).empty());
    s.terminal.Feed("\x1b[?1002h");
    CHECK(EncodeMouse(s.terminal, MouseButton::Left, MouseAction::Press, 1, 2, {}) == "\x1b[M \"#");
    s.terminal.Feed("\x1b[?1006h");
    CHECK(EncodeMouse(s.terminal, MouseButton::Left, MouseAction::Release, 1, 2, {}) == "\x1b[<0;2;3m");
    CHECK(EncodeMouse(s.terminal, MouseButton::WheelDown, MouseAction::Press, 0, 0, {}) == "\x1b[<65;1;1M");
    CHECK(EncodeMouse(s.terminal, MouseButton::Left, MouseAction::Move, 0, 0, {}) == "\x1b[<32;1;1M");
    CHECK(EncodeMouse(s.terminal, MouseButton::None, MouseAction::Move, 0, 0, {}).empty());
    CHECK(EncodePaste(s.terminal, "a\nb\r\nc\x1b[201~") == "a\rb\rc[201~");
    s.terminal.Feed("\x1b[?2004h");
    CHECK(EncodePaste(s.terminal, "x") == "\x1b[200~x\x1b[201~");
}

TEST(SurvivesNonsense)
{
    // Random sequences, with resizing in between. The sanitizers watch.
    std::mt19937 random(1);
    static constexpr std::string_view pieces[] = { "\x1b[", "\x1b]", "\x1bP", "\x1b\\", "\x07", ";", ":", "?", "$", " ", "0", "1", "2", "9999", "65535", "38", "48",
        "m", "H", "J", "K", "L", "M", "P", "@", "X", "S", "T", "r", "h", "l", "b", "p", "q", "t", "u", "s", "1049", "6", "7", "\r", "\n", "\b", "\t", "\x1bM", "\x1b"
        "8", "\x1b#8", "漢", "\xcc\x81", "a", "text", "\xff", "\x1b" "c", "Z", "I", "d", "G" };
    Screen s;
    for (int i = 0; i < 1000000; ++i) {
        s.terminal.Feed(pieces[random() % std::size(pieces)]);
        if (random() % 500 == 0)
            s.terminal.Resize(int(random() % 30), int(random() % 12));
        if (random() % 500 == 0)
            s.terminal.SetHistorySize(int(random() % 40));
        if (random() % 200 == 0) {
            s.Text();
            s.terminal.WordAt({ int(random() % 50), int(random() % 40) });
            s.terminal.Find(U"text", s.terminal.Cursor(), random() % 2, false, true);
        }
        auto const cursor = s.terminal.Cursor();
        if (cursor.line < 0 || cursor.line >= s.terminal.LineCount() || cursor.column < 0 || cursor.column >= s.terminal.Columns()) {
            CHECK(false);
            break;
        }
    }
    CHECK(true);
}

// SPDX-License-Identifier: BSD-2-Clause
#include "Input.h"

namespace Vitre32::VT {

static int Number(Modifiers modifiers) { return 1 + (modifiers.shift ? 1 : 0) + (modifiers.alt ? 2 : 0) + (modifiers.control ? 4 : 0); }

std::string EncodeKey(Terminal const& terminal, Key key, Modifiers modifiers)
{
    int const number = Number(modifiers);
    // Such as ESC [ A, or ESC [ 1 ; 5 A with a modifier.
    auto const letter = [&](char final, bool application) {
        if (number > 1)
            return "\x1b[1;" + std::to_string(number) + final;
        return std::string(application ? "\x1bO" : "\x1b[") + final;
    };
    auto const tilde = [&](int code) {
        return "\x1b[" + std::to_string(code) + (number > 1 ? ';' + std::to_string(number) : std::string()) + '~';
    };
    auto const withAlt = [&](std::string text) { return modifiers.alt ? '\x1b' + text : text; };
    bool const application = terminal.HasApplicationCursorKeys();

    switch (key) {
    case Key::Up:
        return letter('A', application);
    case Key::Down:
        return letter('B', application);
    case Key::Right:
        return letter('C', application);
    case Key::Left:
        return letter('D', application);
    case Key::Home:
        return letter('H', application);
    case Key::End:
        return letter('F', application);
    case Key::Insert:
        return tilde(2);
    case Key::Delete:
        return tilde(3);
    case Key::PageUp:
        return tilde(5);
    case Key::PageDown:
        return tilde(6);
    case Key::Backspace:
        return withAlt(modifiers.control ? "\x08" : "\x7f");
    case Key::Tab:
        return modifiers.shift ? "\x1b[Z" : withAlt("\t");
    case Key::Enter:
        return withAlt(terminal.SendsNewline() ? "\r\n" : "\r");
    case Key::Escape:
        return withAlt("\x1b");
    case Key::F1:
    case Key::F2:
    case Key::F3:
    case Key::F4:
        return letter(char('P' + int(key) - int(Key::F1)), true);
    default:
        break;
    }
    static constexpr int codes[] = { 15, 17, 18, 19, 20, 21, 23, 24 };
    return tilde(codes[int(key) - int(Key::F5)]);
}

std::string EncodeText(std::string_view utf8, Modifiers modifiers)
{
    std::string text(utf8);
    if (modifiers.control && text.size() == 1) {
        char const c = text[0];
        if (c >= 'a' && c <= 'z')
            text[0] = char(c - 'a' + 1);
        else if (c >= '@' && c <= '_')
            text[0] = char(c - '@');
        else if (c == ' ' || c == '2')
            text[0] = 0;
        else if (c >= '3' && c <= '7')
            text[0] = char(c - '3' + 0x1b);
        else if (c == '/')
            text[0] = 0x1f;
        else if (c == '?' || c == '8')
            text[0] = 0x7f;
    }
    if (modifiers.alt && !text.empty())
        text.insert(text.begin(), '\x1b');
    return text;
}

std::string EncodeMouse(Terminal const& terminal, MouseButton button, MouseAction action, int column, int row, Modifiers modifiers)
{
    auto const mode = terminal.Mouse();
    if (mode == MouseMode::None)
        return {};
    if (action == MouseAction::Move && (mode == MouseMode::Click || (mode == MouseMode::Drag && button == MouseButton::None)))
        return {};
    bool const wheel = button == MouseButton::WheelUp || button == MouseButton::WheelDown;
    if (wheel && action != MouseAction::Press)
        return {};

    int code = wheel ? 64 + int(button) - int(MouseButton::WheelUp) : button == MouseButton::None ? 3 : int(button);
    if (action == MouseAction::Move)
        code += 32;
    code += (modifiers.shift ? 4 : 0) + (modifiers.alt ? 8 : 0) + (modifiers.control ? 16 : 0);
    if (terminal.HasSgrMouse()) {
        return "\x1b[<" + std::to_string(code) + ';' + std::to_string(column + 1) + ';' + std::to_string(row + 1)
            + (action == MouseAction::Release ? 'm' : 'M');
    }
    // The old form cannot tell which button was released, nor count far.
    if (action == MouseAction::Release)
        code = (code & ~3) | 3;
    if (column > 222 || row > 222)
        return {};
    return std::string("\x1b[M") + char(32 + code) + char(33 + column) + char(33 + row);
}

std::string EncodePaste(Terminal const& terminal, std::string_view utf8)
{
    std::string text;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        char const c = utf8[i];
        if (c == '\n') {
            if (i == 0 || utf8[i - 1] != '\r')
                text.push_back('\r');
        } else if (c == '\t' || c == '\r' || (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f)) {
            text.push_back(c);
        }
    }
    return terminal.HasBracketedPaste() ? "\x1b[200~" + text + "\x1b[201~" : text;
}

}

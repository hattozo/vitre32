// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreTheme/Canvas.h>

#include <string>
#include <vector>

namespace Vitre::Recovery {

// The windows of the recovery, without anything that draws them or reads keys. There is
// little that they need: they lie above each other, and only the last one can be used.

struct Row {
    std::string id;
    std::vector<std::string> cells;
};

struct Item {
    enum class Kind {
        Text,
        Bold,
        Headline,
        Link,
        Button,
        Picture,
        White, // an area
        Line,  // an etched one
        Edit,  // text that can be scrolled
        List,
        Busy, // a bar that shows that something goes on, or how far, in `chosen`
        Check, // `chosen` is 1 if it is on
    };
    Kind kind;
    Rect place; // in the content of its window
    std::string text;
    std::string id;
    bool isEnabled { true };
    bool isDefault { false }; // what Enter does
    std::vector<int> columns {}; // of a list; `text` has their titles, separated by tabs
    std::vector<Row> rows {};
    int chosen { 0 };
    int top { 0 }; // the first line that is to be seen
    int lines { 0 }; // of an Edit, as the last one who painted it counted them

    bool CanFocus() const { return isEnabled && (kind == Kind::Link || kind == Kind::Button || kind == Kind::Check || kind == Kind::Edit || kind == Kind::List); }
    int VisibleLines() const { return (place.height - 6 - (kind == Kind::List ? 17 : 0)) / LineHeight(); }
    int LineHeight() const { return kind == Kind::List ? 17 : 13; }
    int Lines() const { return kind == Kind::List ? int(rows.size()) : lines; }
};

struct Window {
    std::string id;
    std::string title;
    std::string icon; // empty for none
    int width { 0 };  // of the content
    int height { 0 };
    std::vector<Item> items;
    std::string cancel; // the item of Escape and the X
    int focus { -1 };
};

struct Event {
    enum class Kind {
        Key,
        Move, // by x, y
        Put,  // to x, y, from 0 to 1 on the whole screen
        Press,
        Release,
        Wheel, // y lines
    };
    enum class Key { None, Tab, BackTab, Enter, Space, Escape, Up, Down, PageUp, PageDown, Home, End, Letter };
    Kind kind;
    Key key { Key::None };
    char letter { 0 }; // small
    double x { 0 };
    double y { 0 };
};

class Desk {
public:
    std::vector<Window> const& Windows() const { return m_windows; }
    void Open(Window);
    void Close(std::string const& id);
    // In the same place as the one that is there
    void Replace(Window);
    // Null if it isn't there
    Item* Find(std::string const& window, std::string const& item);

    // Around the middle of the screen, with the frame
    Rect PlaceOf(Window const&) const;
    Rect CloseButtonOf(Window const&) const;
    // The place of the content within PlaceOf()
    static Rect ContentOf(Window const&);

    // How large the smallest of all screens is
    void SetScreen(int width, int height);
    int PointerX() const { return int(m_x); }
    int PointerY() const { return int(m_y); }
    bool HasPointer() const { return m_hasPointer; } // nobody may have a mouse
    bool IsOverLink() const;
    // Which item of the last window is held down: its index, or -1. The X is -2.
    int Pressed() const { return m_isInside ? m_pressed : -1; }

    // What was chosen thereby: "WINDOW ITEM", or nothing
    std::string Handle(Event const&);

    // Each change of anything but the pointer makes it another one.
    unsigned Generation() const { return m_generation; }
    void Changed() { ++m_generation; }

private:
    int ItemAt(double x, double y) const; // the X is -2
    std::string Choose(int item);
    void MoveFocus(int by);
    void Scroll(Item&, int by);

    std::vector<Window> m_windows;
    double m_x { 0 };
    double m_y { 0 };
    int m_width { 800 };
    int m_height { 600 };
    bool m_hasPointer { false };
    int m_pressed { -1 };
    bool m_isInside { false };
    unsigned m_generation { 1 };
};

// Without the "&" before the letter that chooses it with Alt
std::string PlainText(std::string const&);

}

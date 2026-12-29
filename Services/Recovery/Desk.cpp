// SPDX-License-Identifier: BSD-2-Clause
#include "Desk.h"

#include <LibVitreTheme/StylePainter.h>

#include <algorithm>
#include <cctype>

namespace Vitre::Recovery {

static WindowLayout LayoutOf(Window const& window)
{
    static Theme const theme;
    return StylePainter::LayoutWindow(window.width, window.height, 1, theme, false, !window.icon.empty());
}

static bool Contains(Rect const& rect, double x, double y) { return x >= rect.x && y >= rect.y && x < rect.Right() && y < rect.Bottom(); }

std::string PlainText(std::string const& text)
{
    auto plain = text;
    std::erase(plain, '&');
    return plain;
}

void Desk::Open(Window window)
{
    if (window.focus < 0) {
        auto const list = std::ranges::find(window.items, Item::Kind::List, &Item::kind);
        if (list != window.items.end())
            window.focus = int(list - window.items.begin());
        for (std::size_t i = 0; i < window.items.size() && window.focus < 0; ++i) {
            if (window.items[i].CanFocus() && window.items[i].isDefault)
                window.focus = int(i);
        }
        for (std::size_t i = 0; i < window.items.size() && window.focus < 0; ++i) {
            if (window.items[i].CanFocus())
                window.focus = int(i);
        }
    }
    m_pressed = -1;
    m_windows.push_back(std::move(window));
    Changed();
}

void Desk::Close(std::string const& id)
{
    m_pressed = -1;
    std::erase_if(m_windows, [&](auto const& window) { return window.id == id; });
    Changed();
}

void Desk::Replace(Window window)
{
    Close(window.id);
    Open(std::move(window));
}

Item* Desk::Find(std::string const& windowId, std::string const& id)
{
    for (auto& window : m_windows) {
        if (window.id != windowId)
            continue;
        for (auto& item : window.items) {
            if (item.id == id)
                return &item;
        }
    }
    return nullptr;
}

Rect Desk::PlaceOf(Window const& window) const
{
    auto const frame = LayoutOf(window).frame;
    return { -frame.width / 2, -frame.height / 2, frame.width, frame.height };
}

Rect Desk::ContentOf(Window const& window) { return LayoutOf(window).content; }

Rect Desk::CloseButtonOf(Window const& window) const
{
    auto const place = PlaceOf(window);
    return LayoutOf(window).buttons[0].Translated(place.x, place.y);
}

void Desk::SetScreen(int width, int height)
{
    m_width = width;
    m_height = height;
}

int Desk::ItemAt(double x, double y) const
{
    if (m_windows.empty())
        return -1;
    auto const& window = m_windows.back();
    if (!window.cancel.empty() && Contains(CloseButtonOf(window), x, y))
        return -2;
    auto const place = PlaceOf(window);
    auto const content = ContentOf(window);
    for (std::size_t i = 0; i < window.items.size(); ++i) {
        if (window.items[i].CanFocus() && Contains(window.items[i].place.Translated(place.x + content.x, place.y + content.y), x, y))
            return int(i);
    }
    return -1;
}

bool Desk::IsOverLink() const
{
    int const item = ItemAt(m_x, m_y);
    return item >= 0 && m_windows.back().items[std::size_t(item)].kind == Item::Kind::Link;
}

std::string Desk::Choose(int index)
{
    if (m_windows.empty())
        return {};
    auto& window = m_windows.back();
    if (index == -2)
        return window.cancel.empty() ? std::string() : window.id + " " + window.cancel;
    if (index < 0)
        return {};
    auto& item = window.items[std::size_t(index)];
    if (item.isEnabled && item.kind == Item::Kind::Check) {
        item.chosen = !item.chosen;
        Changed();
        return window.id + " " + item.id;
    }
    if (!item.isEnabled || (item.kind != Item::Kind::Link && item.kind != Item::Kind::Button))
        return {};
    return window.id + " " + item.id;
}

void Desk::MoveFocus(int by)
{
    if (m_windows.empty())
        return;
    auto& window = m_windows.back();
    int const count = int(window.items.size());
    int next = window.focus < 0 ? 0 : window.focus;
    for (int i = 0; i < count; ++i) {
        next = (next + by + count) % count;
        if (window.items[std::size_t(next)].CanFocus()) {
            window.focus = next;
            Changed();
            return;
        }
    }
}

void Desk::Scroll(Item& item, int by)
{
    int const most = std::max(0, item.Lines() - item.VisibleLines());
    if (item.kind == Item::Kind::List) {
        item.chosen = std::clamp(item.chosen + by, 0, std::max(0, item.Lines() - 1));
        item.top = std::clamp(item.top, std::max(0, item.chosen - item.VisibleLines() + 1), item.chosen);
    } else {
        item.top = std::clamp(item.top + by, 0, most);
    }
    Changed();
}

std::string Desk::Handle(Event const& event)
{
    using Key = Event::Key;
    auto* window = m_windows.empty() ? nullptr : &m_windows.back();
    auto* focused = window && window->focus >= 0 ? &window->items[std::size_t(window->focus)] : nullptr;
    auto const isLong = [](Item const& item) { return item.kind == Item::Kind::Edit || item.kind == Item::Kind::List; };
    bool const canScroll = focused && isLong(*focused);
    // Whatever has the focus, there is only one thing that these can mean.
    using enum Event::Key;
    if (window && !canScroll && (event.kind == Event::Kind::Wheel || event.key == PageUp || event.key == PageDown || event.key == Home || event.key == End)) {
        auto const found = std::ranges::find_if(window->items, isLong);
        if (found == window->items.end())
            return {};
        if (event.kind == Event::Kind::Wheel)
            Scroll(*found, int(event.y));
        else
            Scroll(*found, event.key == PageUp ? 1 - found->VisibleLines() : event.key == PageDown ? found->VisibleLines() - 1 : event.key == Home ? -found->Lines() : found->Lines());
        return {};
    }
    switch (event.kind) {
    case Event::Kind::Move:
    case Event::Kind::Put: {
        m_hasPointer = true;
        m_x = event.kind == Event::Kind::Put ? (event.x - 0.5) * m_width : m_x + event.x;
        m_y = event.kind == Event::Kind::Put ? (event.y - 0.5) * m_height : m_y + event.y;
        m_x = std::clamp(m_x, -m_width / 2.0, m_width / 2.0 - 1);
        m_y = std::clamp(m_y, -m_height / 2.0, m_height / 2.0 - 1);
        if (bool const isInside = m_pressed != -1 && ItemAt(m_x, m_y) == m_pressed; isInside != m_isInside) {
            m_isInside = isInside;
            Changed();
        }
        return {};
    }
    case Event::Kind::Press: {
        if (!m_hasPointer || !window)
            return {};
        m_pressed = ItemAt(m_x, m_y);
        m_isInside = m_pressed != -1;
        if (m_pressed >= 0) {
            window->focus = m_pressed;
            auto& item = window->items[std::size_t(m_pressed)];
            if (item.kind == Item::Kind::List || item.kind == Item::Kind::Edit) {
                auto const place = PlaceOf(*window);
                auto const area = item.place.Translated(place.x + ContentOf(*window).x, place.y + ContentOf(*window).y);
                int const y = int(m_y) - area.y - 2 - (item.kind == Item::Kind::List ? 17 : 0);
                // The scrollbar: a click at its ends moves one line, between them a page.
                if (item.Lines() > item.VisibleLines() && m_x >= area.Right() - 18) {
                    int const height = area.height - 4 - (item.kind == Item::Kind::List ? 17 : 0);
                    int const thumb = 16 + (height - 32) * (item.top + item.VisibleLines() / 2) / std::max(1, item.Lines());
                    Scroll(item, y < 16 ? -1 : y >= height - 16 ? 1 : (y < thumb ? -1 : 1) * item.VisibleLines());
                } else if (item.kind == Item::Kind::List && y >= 0 && item.top + y / item.LineHeight() < item.Lines()) {
                    item.chosen = item.top + y / item.LineHeight();
                }
            }
        }
        Changed();
        return {};
    }
    case Event::Kind::Release: {
        int const pressed = m_isInside ? m_pressed : -1;
        m_pressed = -1;
        m_isInside = false;
        Changed();
        return Choose(pressed);
    }
    case Event::Kind::Wheel:
        if (canScroll)
            Scroll(*focused, int(event.y));
        return {};
    case Event::Kind::Key:
        break;
    }
    if (!window)
        return {};
    int const page = canScroll ? std::max(1, focused->VisibleLines() - 1) : 0;
    switch (event.key) {
    case Key::Tab:
        MoveFocus(1);
        return {};
    case Key::BackTab:
        MoveFocus(-1);
        return {};
    case Key::Escape:
        return Choose(-2);
    case Key::Enter:
        if (focused && (focused->kind == Item::Kind::Link || focused->kind == Item::Kind::Button))
            return Choose(window->focus);
        for (std::size_t i = 0; i < window->items.size(); ++i) {
            if (window->items[i].isDefault)
                return Choose(int(i));
        }
        return {};
    case Key::Space:
        return Choose(window->focus);
    case Key::Up:
    case Key::Down:
        if (canScroll)
            Scroll(*focused, event.key == Key::Up ? -1 : 1);
        else
            MoveFocus(event.key == Key::Up ? -1 : 1);
        return {};
    case Key::PageUp:
    case Key::PageDown:
        if (canScroll)
            Scroll(*focused, event.key == Key::PageUp ? -page : page);
        return {};
    case Key::Home:
    case Key::End:
        if (canScroll)
            Scroll(*focused, event.key == Key::Home ? -focused->Lines() : focused->Lines());
        return {};
    case Key::Letter:
        for (std::size_t i = 0; i < window->items.size(); ++i) {
            auto const& text = window->items[i].text;
            auto const at = window->items[i].kind == Item::Kind::Button ? text.find('&') : std::string::npos;
            if (at != std::string::npos && at + 1 < text.size() && std::tolower(static_cast<unsigned char>(text[at + 1])) == event.letter)
                return Choose(int(i));
        }
        return {};
    case Key::None:
        break;
    }
    return {};
}

}

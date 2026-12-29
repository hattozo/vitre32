// SPDX-License-Identifier: BSD-2-Clause
#include "Texts.h"

#include <algorithm>
#include <cctype>

namespace Vitre::Import {

namespace {

constexpr std::uint32_t Menu = 4;
constexpr std::uint32_t Dialog = 5;
constexpr std::uint32_t MessageTable = 11;
// More than any real one has
constexpr std::size_t MaxLength = 65536;
constexpr int MaxControls = 2000;

using Texts = std::map<std::string, std::string>;

std::string Id(PortableExecutable::Name const& name) { return name.text.empty() ? std::to_string(name.id) : name.text; }

void Add(Texts& texts, std::string const& place, std::string text)
{
    if (!text.empty())
        texts.emplace(place, std::move(text));
}

// A text that ends with a null, from `at` on, which then lies behind it
std::string NextText(Bytes data, std::size_t& at)
{
    std::size_t units = 0;
    while (data.U16(at + 2 * units) != 0) {
        if (++units > MaxLength)
            throw Error("a text is too long");
    }
    auto text = FromUtf16(data, at, units);
    at += 2 * units + 2;
    return text;
}

// The same, or a number behind 0xffff, for which there is no text
std::string NextTextOrNumber(Bytes data, std::size_t& at)
{
    if (data.U16(at) != 0xffff)
        return NextText(data, at);
    at += 4;
    return {};
}

void Align(std::size_t& at) { at = (at + 3) & ~std::size_t(3); }

void ReadStrings(PortableExecutable::Resource const& block, Texts& texts)
{
    if (block.name.id == 0)
        return;
    std::size_t at = 0;
    for (std::uint32_t i = 0; i < 16; ++i) {
        auto const length = block.data.U16(at);
        Add(texts, "S" + std::to_string((block.name.id - 1) * 16 + i), FromUtf16(block.data, at + 2, length));
        at += 2 + 2 * std::size_t(length);
    }
}

void ReadMessages(Bytes data, Texts& texts)
{
    auto const blocks = data.U32(0);
    for (std::size_t i = 0; i < blocks; ++i) {
        auto const first = data.U32(4 + 12 * i);
        auto const last = data.U32(8 + 12 * i);
        std::size_t at = data.U32(12 + 12 * i);
        for (std::uint64_t id = first; id <= last; ++id) {
            std::size_t const length = data.U16(at);
            if (length < 4)
                throw Error("a message is damaged");
            if (data.U16(at + 2) == 1) {
                auto text = FromUtf16(data, at + 4, (length - 4) / 2);
                while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
                    text.pop_back();
                Add(texts, "G" + std::to_string(id), std::move(text));
            }
            at += length;
        }
    }
}

void ReadDialog(std::string const& name, Bytes data, Texts& texts)
{
    bool const isNew = data.U16(0) == 1 && data.U16(2) == 0xffff;
    auto const style = data.U32(isNew ? 12 : 0);
    int const count = data.U16(isNew ? 16 : 8);
    std::size_t at = isNew ? 26 : 18;
    NextTextOrNumber(data, at); // the menu
    NextTextOrNumber(data, at); // the class
    Add(texts, "D" + name + ".0", NextText(data, at));
    if (style & 0x40) {
        at += isNew ? 6 : 2;
        NextText(data, at); // the font
    }
    for (int i = 1; i <= std::min(count, MaxControls); ++i) {
        Align(at);
        at += isNew ? 24 : 18;
        NextTextOrNumber(data, at);
        Add(texts, "D" + name + "." + std::to_string(i), NextTextOrNumber(data, at));
        at += 2 + std::size_t(data.U16(at));
    }
}

// Of the older kind
void ReadItems(std::string const& place, Bytes data, std::size_t& at, Texts& texts, int depth)
{
    if (depth > 16)
        throw Error("a menu is too deep");
    for (int i = 1; i <= MaxControls; ++i) {
        auto const flags = data.U16(at);
        at += (flags & 0x10) ? 2 : 4;
        auto const here = place + "." + std::to_string(i);
        Add(texts, here, NextText(data, at));
        if (flags & 0x10)
            ReadItems(here, data, at, texts, depth + 1);
        if (flags & 0x80)
            return;
    }
}

void ReadNewItems(std::string const& place, Bytes data, std::size_t& at, Texts& texts, int depth)
{
    if (depth > 16)
        throw Error("a menu is too deep");
    for (int i = 1; i <= MaxControls; ++i) {
        Align(at);
        auto const flags = data.U16(at + 12);
        at += 14;
        auto const here = place + "." + std::to_string(i);
        Add(texts, here, NextText(data, at));
        if (flags & 1) {
            Align(at);
            at += 4; // its help
            ReadNewItems(here, data, at, texts, depth + 1);
        }
        if (flags & 0x80)
            return;
    }
}

void ReadMenu(std::string const& name, Bytes data, Texts& texts)
{
    bool const isNew = data.U16(0) == 1;
    std::size_t at = 4 + std::size_t(data.U16(2));
    if (isNew)
        ReadNewItems("M" + name, data, at, texts, 0);
    else
        ReadItems("M" + name, data, at, texts, 0);
}

}

std::map<std::string, std::string> ReadTexts(PortableExecutable const& file)
{
    Texts texts;
    for (auto const& resource : file.Resources()) {
        if (!resource.type.text.empty())
            continue;
        // What was read before an error stays.
        try {
            if (resource.type.id == PortableExecutable::String)
                ReadStrings(resource, texts);
            else if (resource.type.id == MessageTable)
                ReadMessages(resource.data, texts);
            else if (resource.type.id == Dialog)
                ReadDialog(Id(resource.name), resource.data, texts);
            else if (resource.type.id == Menu)
                ReadMenu(Id(resource.name), resource.data, texts);
        } catch (Error const&) {
        }
    }
    return texts;
}

std::string ToOurForm(std::string const& text)
{
    std::string out;
    int next = 1;
    for (std::size_t i = 0; i < text.size(); ++i) {
        char const c = text[i];
        if (c == '\t')
            break;
        if (c == '\r')
            continue;
        if (c != '%' || i + 1 >= text.size()) {
            out += c;
            continue;
        }
        if (text[i + 1] == '%') {
            out += '%';
            ++i;
            continue;
        }
        if (text[i + 1] >= '1' && text[i + 1] <= '9') {
            // %1, or %1!s! with how it is written
            out += '%';
            out += text[++i];
            if (i + 1 < text.size() && text[i + 1] == '!') {
                if (auto const end = text.find('!', i + 2); end != std::string::npos && end - i < 12)
                    i = end;
            }
            continue;
        }
        // %s, %d, %I64u, %.2f, %ls
        auto end = text.find_first_not_of("0123456789.-+#hlwI", i + 1);
        if (end != std::string::npos && std::string_view("sSdiucCxXf").find(text[end]) != std::string_view::npos && next <= 9) {
            out += '%' + std::to_string(next++);
            i = end;
        } else {
            out += c;
        }
    }
    return out;
}

static bool EndsWith(std::string const& text, std::initializer_list<std::string_view> endings, std::size_t& length)
{
    for (auto const ending : endings) {
        if (text.ends_with(ending)) {
            length = ending.size();
            return true;
        }
    }
    return false;
}

static std::string Places(std::string const& text)
{
    std::string places;
    for (std::size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] == '%' && text[i + 1] >= '1' && text[i + 1] <= '9' && places.find(text[i + 1]) == std::string::npos)
            places += text[i + 1];
    }
    std::ranges::sort(places);
    return places;
}

static bool HasMnemonic(std::string const& text)
{
    for (std::size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] == '&' && text[i + 1] != ' ' && (text[i + 1] != '&' || (++i, false)))
            return true;
    }
    return false;
}

std::string Fitted(std::string const& wanted, std::string const& theirs)
{
    // Spaces around it are for how it is put together with others.
    auto const first = wanted.find_first_not_of(' ');
    if (first == std::string::npos)
        return {};
    auto const last = wanted.find_last_not_of(' ');
    auto const ours = wanted.substr(first, last - first + 1);
    auto text = ToOurForm(theirs);
    text.erase(0, std::min(text.find_first_not_of(' '), text.size()));
    // Links
    for (std::size_t at = 0; (at = text.find('<', at)) != std::string::npos;) {
        auto const from = text.substr(at + 1, 2);
        auto const end = text.find('>', at);
        if (end != std::string::npos && (from == "A " || from == "a " || from == "A>" || from == "a>" || from == "/A" || from == "/a"))
            text.erase(at, end - at + 1);
        else
            ++at;
    }
    if (!HasMnemonic(ours))
        text = WithoutMnemonic(text);
    if (ours.find('\n') == std::string::npos) {
        std::string line;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '\n')
                line += text[i];
            // Languages without spaces between words have none here either.
            else if (!line.empty() && std::uint8_t(line.back()) < 0x80 && line.back() != ' ' && i + 1 < text.size() && std::uint8_t(text[i + 1]) < 0x80)
                line += ' ';
        }
        text = line;
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\n'))
        text.pop_back();
    // In Japanese, the letter may stand behind what a text ends with.
    std::string letter;
    if (text.size() > 4 && text.ends_with(')') && text[text.size() - 4] == '(' && text[text.size() - 3] == '&') {
        letter = text.substr(text.size() - 4);
        text.resize(text.size() - 4);
    }
    std::size_t length = 0;
    auto const same = [&](std::initializer_list<std::string_view> endings, char const* usual) {
        std::size_t ignored = 0;
        bool const isOurs = EndsWith(ours, endings, ignored);
        bool const isTheirs = EndsWith(text, endings, length);
        if (isTheirs && !isOurs)
            text.resize(text.size() - length);
        else if (isOurs && !isTheirs && *usual)
            return std::string(usual);
        return std::string();
    };
    auto end = same({ "...", "\u2026" }, "...");
    end += same({ ":", "\uff1a" }, ":");
    if (end.empty() && !ours.ends_with("..."))
        same({ ".", "\u3002" }, "");
    // Then the letter is ours, as in "表示(&V)".
    if (letter.empty() && HasMnemonic(ours) && !HasMnemonic(text)) {
        for (std::size_t i = 0; i + 1 < ours.size(); ++i) {
            if (ours[i] == '&' && std::isalnum(std::uint8_t(ours[i + 1]))) {
                letter = std::string("(&") + char(std::toupper(std::uint8_t(ours[i + 1]))) + ")";
                break;
            }
        }
        // Where the words have it themselves, nobody writes it behind them.
        bool const hasLetters = std::ranges::any_of(text, [](char c) { return std::uint8_t(c) >= 0xe3 && std::uint8_t(c) <= 0xed; });
        if (!hasLetters && letter.size() == 4) {
            auto const at = std::ranges::find_if(text, [&](char c) { return std::toupper(std::uint8_t(c)) == letter[2]; });
            if (at != text.end())
                text.insert(at, '&');
        }
        if (!hasLetters)
            letter.clear();
    }
    text += letter + end;
    if (text.empty() || Places(ours) != Places(text))
        return {};
    return wanted.substr(0, first) + text + wanted.substr(last + 1);
}

std::string WithoutMnemonic(std::string const& text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        // "(&O)" goes as a whole.
        if (text[i] == '(' && i + 3 < text.size() && text[i + 1] == '&' && text[i + 2] != '&' && text[i + 3] == ')') {
            i += 3;
            if (!out.empty() && out.back() == ' ')
                out.pop_back();
            continue;
        }
        if (text[i] == '&') {
            if (i + 1 < text.size() && text[i + 1] == '&')
                out += text[i++];
            continue;
        }
        out += text[i];
    }
    return out;
}

}

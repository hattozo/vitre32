// SPDX-License-Identifier: BSD-2-Clause
#include "SetupInf.h"

#include <algorithm>
#include <charconv>
#include <utility>

namespace Vitre::Import {

static char Lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }

std::string ToLower(std::string_view text)
{
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(), Lower);
    return lower;
}

bool EqualsIgnoringCase(std::string_view a, std::string_view b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return Lower(x) == Lower(y); });
}

static std::string_view Trimmed(std::string_view text)
{
    auto const from = text.find_first_not_of(" \t\r");
    if (from == std::string_view::npos)
        return {};
    return text.substr(from, text.find_last_not_of(" \t\r") - from + 1);
}

static std::string Unquoted(std::string_view text)
{
    text = Trimmed(text);
    if (text.size() < 2 || text.front() != '"' || text.back() != '"')
        return std::string(text);
    std::string result;
    for (std::size_t i = 1; i + 1 < text.size(); ++i) {
        result += text[i];
        if (text[i] == '"' && text[i + 1] == '"')
            ++i; // a doubled quote
    }
    return result;
}

static std::vector<std::string_view> Fields(std::string_view line)
{
    std::vector<std::string_view> fields;
    bool quoted = false;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= line.size(); ++i) {
        if (i < line.size() && line[i] == '"')
            quoted = !quoted;
        if (i == line.size() || (line[i] == ',' && !quoted)) {
            fields.push_back(line.substr(start, i - start));
            start = i + 1;
        }
    }
    return fields;
}

SetupInf SetupInf::Parse(Bytes data)
{
    std::string text;
    if (data.StartsWith("\xff\xfe")) {
        text = FromUtf16(data, 2, (data.Size() - 2) / 2);
    } else {
        text.reserve(data.Size());
        for (std::size_t i = 0; i < data.Size(); ++i) {
            // Latin-1
            auto const c = data.Data()[i];
            if (c < 0x80) {
                text += char(c);
            } else {
                text += char(0xc0 | c >> 6);
                text += char(0x80 | (c & 0x3f));
            }
        }
    }

    SetupInf inf;
    std::map<std::string, std::string> strings;
    std::string section;
    std::string pending;
    std::string_view rest = text;
    while (!rest.empty()) {
        auto const end = rest.find('\n');
        auto part = Trimmed(rest.substr(0, end));
        rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
        // A comment, unless it is in quotes.
        bool quoted = false;
        for (std::size_t i = 0; i < part.size(); ++i) {
            if (part[i] == '"')
                quoted = !quoted;
            if (part[i] == ';' && !quoted) {
                part = Trimmed(part.substr(0, i));
                break;
            }
        }
        if (part.ends_with('\\') && !quoted) {
            pending += part.substr(0, part.size() - 1);
            continue;
        }
        std::string const line = std::exchange(pending, {}) + std::string(part);
        if (line.empty())
            continue;
        if (line.front() == '[') {
            section = ToLower(std::string_view(line).substr(1, line.find(']') - 1));
            continue;
        }

        auto const fields = Fields(line);
        auto const root = Trimmed(fields[0]);
        if ((EqualsIgnoringCase(root, "HKCU") || EqualsIgnoringCase(root, "HKLM") || EqualsIgnoringCase(root, "HKCR")) && fields.size() >= 2) {
            if (section.starts_with("delreg"))
                continue;
            Value value { Unquoted(fields[1]), fields.size() > 2 ? Unquoted(fields[2]) : "", "", {} };
            std::uint32_t flags = 0;
            if (fields.size() > 3) {
                auto number = Trimmed(fields[3]);
                int base = 10;
                if (number.starts_with("0x") || number.starts_with("0X")) {
                    number.remove_prefix(2);
                    base = 16;
                }
                std::from_chars(number.data(), number.data() + number.size(), flags, base);
            }
            if ((flags & 1) && (flags >> 16) != 1) {
                for (std::size_t i = 4; i < fields.size(); ++i) {
                    auto const digits = Trimmed(fields[i]);
                    unsigned byte = 0;
                    if (auto const [last, error] = std::from_chars(digits.data(), digits.data() + digits.size(), byte, 16);
                        error == std::errc {} && last == digits.data() + digits.size() && byte < 256)
                        value.binary.push_back(std::uint8_t(byte));
                }
            } else if (fields.size() > 4) {
                value.text = Unquoted(fields[4]);
            }
            inf.m_values.push_back(std::move(value));
        } else if (auto const equals = line.find('='); equals != std::string::npos) {
            auto const name = ToLower(Unquoted(std::string_view(line).substr(0, equals)));
            auto const value = Unquoted(std::string_view(line).substr(equals + 1));
            (section == "strings" ? strings : inf.m_entries)[name] = value;
        }
    }

    // %NAME% stands for a text at the end of the file.
    auto const expand = [&](std::string& where) {
        std::string result;
        std::size_t at = 0;
        while (at < where.size()) {
            auto const from = where.find('%', at);
            auto const to = from == std::string::npos ? from : where.find('%', from + 1);
            if (to == std::string::npos)
                break;
            auto const found = strings.find(ToLower(std::string_view(where).substr(from + 1, to - from - 1)));
            result += where.substr(at, from - at);
            result += found != strings.end() ? found->second : where.substr(from, to - from + 1);
            at = to + 1;
        }
        where = result + (at < where.size() ? where.substr(at) : "");
    };
    for (auto& value : inf.m_values) {
        expand(value.key);
        expand(value.name);
        expand(value.text);
    }
    return inf;
}

std::optional<std::string> SetupInf::Text(std::string_view key, std::string_view name) const
{
    for (auto const& value : m_values) {
        if (EqualsIgnoringCase(value.key, key) && EqualsIgnoringCase(value.name, name))
            return value.text;
    }
    return {};
}

std::optional<std::string> SetupInf::Entry(std::string_view name) const
{
    auto const found = m_entries.find(ToLower(name));
    return found == m_entries.end() ? std::nullopt : std::optional(found->second);
}

}

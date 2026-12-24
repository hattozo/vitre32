// SPDX-License-Identifier: BSD-2-Clause
#include "Parser.h"

#include <algorithm>

namespace Vitre32::VT {

static constexpr char32_t s_replacement = 0xfffd;
static constexpr std::size_t s_maximumParameters = 32;
// Enough for a large text on the clipboard. The rest is dropped.
static constexpr std::size_t s_maximumString = 8 * 1024 * 1024;

void Parser::Feed(std::string_view data)
{
    for (char const c : data)
        Byte(static_cast<unsigned char>(c));
}

void Parser::Enter(State state)
{
    m_state = state;
    m_stringEscape = false;
    m_intermediates.clear();
    m_parameters.m_values.clear();
    m_string.clear();
}

void Parser::Finish()
{
    auto const state = m_state;
    auto const text = std::move(m_string);
    Enter(State::Ground);
    if (state == State::Osc)
        m_handler.Osc(text);
    else if (state == State::Dcs)
        m_handler.Dcs(text);
}

void Parser::Decode(unsigned char byte)
{
    if (m_remaining > 0) {
        if ((byte & 0xc0) == 0x80) {
            m_codePoint = m_codePoint << 6 | (byte & 0x3f);
            if (--m_remaining == 0) {
                bool const valid = m_codePoint >= m_minimum && m_codePoint <= 0x10ffff && (m_codePoint < 0xd800 || m_codePoint > 0xdfff);
                // C1 controls have no picture.
                if (!valid || m_codePoint >= 0xa0)
                    m_handler.Print(valid ? m_codePoint : s_replacement);
            }
            return;
        }
        m_remaining = 0;
        m_handler.Print(s_replacement);
    }
    if (byte < 0x80) {
        m_handler.Print(byte);
    } else if ((byte & 0xe0) == 0xc0) {
        m_codePoint = byte & 0x1f;
        m_minimum = 0x80;
        m_remaining = 1;
    } else if ((byte & 0xf0) == 0xe0) {
        m_codePoint = byte & 0x0f;
        m_minimum = 0x800;
        m_remaining = 2;
    } else if ((byte & 0xf8) == 0xf0) {
        m_codePoint = byte & 0x07;
        m_minimum = 0x10000;
        m_remaining = 3;
    } else {
        m_handler.Print(s_replacement);
    }
}

void Parser::Byte(unsigned char byte)
{
    // Strings contain anything up to their end.
    if (m_state == State::Osc || m_state == State::Dcs || m_state == State::Ignored) {
        if (m_stringEscape) {
            // Either ESC \, or the string was abandoned for a new sequence.
            m_stringEscape = false;
            if (byte == '\\') {
                Finish();
                return;
            }
            Enter(State::Escape);
        } else if (byte == 0x1b) {
            m_stringEscape = true;
            return;
        } else if (byte == 0x07 && m_state == State::Osc) {
            Finish();
            return;
        } else if (byte == 0x18 || byte == 0x1a) {
            Enter(State::Ground);
            return;
        } else {
            if (m_state != State::Ignored && m_string.size() < s_maximumString)
                m_string.push_back(char(byte));
            return;
        }
    }

    if (byte == 0x1b) {
        if (m_remaining > 0) {
            m_remaining = 0;
            m_handler.Print(s_replacement);
        }
        Enter(State::Escape);
        return;
    }
    if (byte == 0x18 || byte == 0x1a) {
        Enter(State::Ground);
        return;
    }
    // Controls act even in the middle of a sequence.
    if (byte < 0x20) {
        m_handler.Control(char(byte));
        return;
    }
    if (byte == 0x7f)
        return;

    switch (m_state) {
    case State::Ground:
        Decode(byte);
        break;

    case State::Escape:
        switch (byte) {
        case '[':
            Enter(State::Csi);
            return;
        case ']':
            Enter(State::Osc);
            return;
        case 'P':
            Enter(State::Dcs);
            return;
        case 'X':
        case '^':
        case '_':
            Enter(State::Ignored);
            return;
        default:
            break;
        }
        [[fallthrough]];
    case State::EscapeIntermediate:
        if (byte < 0x30) {
            m_state = State::EscapeIntermediate;
            if (m_intermediates.size() < 4)
                m_intermediates.push_back(char(byte));
            return;
        }
        if (byte < 0x7f) {
            auto const intermediates = std::move(m_intermediates);
            Enter(State::Ground);
            m_handler.Escape(intermediates, char(byte));
        } else {
            Enter(State::Ground);
        }
        break;

    case State::Csi: {
        auto& values = m_parameters.m_values;
        if (byte >= '0' && byte <= '9') {
            if (values.empty())
                values.push_back({});
            auto& number = values.back().number;
            number = std::min(std::max(number, 0) * 10 + (byte - '0'), 65535);
        } else if (byte == ';' || byte == ':') {
            if (values.empty())
                values.push_back({});
            if (values.size() >= s_maximumParameters)
                m_state = State::CsiIgnore;
            else
                values.push_back({ -1, byte == ':' });
        } else if (byte >= 0x3c && byte <= 0x3f) {
            if (values.empty() && m_intermediates.empty())
                m_intermediates.push_back(char(byte));
            else
                m_state = State::CsiIgnore;
        } else if (byte < 0x30) {
            if (m_intermediates.size() < 4)
                m_intermediates.push_back(char(byte));
        } else if (byte < 0x7f) {
            auto const intermediates = std::move(m_intermediates);
            auto const parameters = std::move(m_parameters);
            Enter(State::Ground);
            m_handler.Csi(intermediates, parameters, char(byte));
        } else {
            m_state = State::CsiIgnore;
        }
        break;
    }

    case State::CsiIgnore:
        if (byte >= 0x40 && byte < 0x7f)
            Enter(State::Ground);
        break;

    default:
        break;
    }
}

}

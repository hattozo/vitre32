// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Vitre32::VT {

// The numbers of a control sequence, such as 38:2::255:0:0 or 1;31.
class Parameters {
public:
    struct Value {
        int number { -1 };      // -1 if left out
        bool isSub { false };   // came after a colon
    };

    std::size_t Count() const { return m_values.size(); }
    Value const& At(std::size_t i) const { return m_values[i]; }
    // The fallback also stands in for zero, as most sequences want.
    int Get(std::size_t i, int fallback) const { return i < m_values.size() && m_values[i].number > 0 ? m_values[i].number : fallback; }
    int GetZero(std::size_t i) const { return Get(i, 0); }

private:
    friend class Parser;
    std::vector<Value> m_values;
};

// Takes the output of a program apart, following Paul Williams' state machine
// for the DEC terminals. Malformed input never stops it.
class Parser {
public:
    class Handler {
    public:
        virtual ~Handler() = default;
        virtual void Print(char32_t) = 0;
        virtual void Control(char) = 0; // C0
        // `intermediates` holds the private marker, if any, and then the rest.
        virtual void Escape(std::string_view intermediates, char final) = 0;
        virtual void Csi(std::string_view intermediates, Parameters const&, char final) = 0;
        virtual void Osc(std::string_view) = 0;
        virtual void Dcs(std::string_view) = 0; // everything between ESC P and ST
    };

    explicit Parser(Handler& handler)
        : m_handler(handler)
    {
    }

    void Feed(std::string_view);

private:
    enum class State { Ground, Escape, EscapeIntermediate, Csi, CsiIgnore, Osc, Dcs, Ignored };
    void Byte(unsigned char);
    void Decode(unsigned char);
    void Finish();
    void Enter(State);

    Handler& m_handler;
    State m_state { State::Ground };
    bool m_stringEscape { false }; // an ESC within a string, perhaps of its ST
    std::string m_intermediates;
    Parameters m_parameters;
    std::string m_string;
    char32_t m_codePoint { 0 };
    char32_t m_minimum { 0 };
    int m_remaining { 0 }; // bytes of the UTF-8 sequence
};

}

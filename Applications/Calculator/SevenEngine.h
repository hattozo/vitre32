// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Calculator.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Vitre {

enum class Binary { Add, Subtract, Multiply, Divide, Power, Root, Modulo, And, Or, Xor, ShiftLeft, ShiftRight };

// Whole numbers of 8 to 64 bits, whose highest bit is the sign
std::int64_t FitInto(std::int64_t, int bits);
std::int64_t Rotate(std::int64_t, int bits, bool toLeft);
std::string InBase(std::int64_t, int base, int bits); // in base 10 with a sign, otherwise all bits
// Nothing if it is no number of that base, or too large
std::optional<std::int64_t> FromBase(std::string const&, int base, int bits);

// What was entered and still waits for its other half. In the scientific and the
// programmer's calculator, multiplication comes before addition, and there are brackets.
template<typename T>
class Chain final {
public:
    using Compute = std::function<std::optional<T>(T, Binary, T)>;
    explicit Chain(Compute compute)
        : m_compute(std::move(compute))
    {
    }
    // Returns what to show, or nothing after an error.
    std::optional<T> Push(T value, Binary operation, bool hasPrecedence)
    {
        while (!m_waiting.empty() && !m_waiting.back().isBracket && (!hasPrecedence || Rank(m_waiting.back().operation) >= Rank(operation))) {
            auto const result = m_compute(m_waiting.back().left, m_waiting.back().operation, value);
            if (!result)
                return {};
            value = *result;
            m_waiting.pop_back();
        }
        m_waiting.push_back({ value, operation, false });
        return value;
    }
    // Another one instead of the last
    void Replace(Binary operation, bool hasPrecedence)
    {
        if (m_waiting.empty() || m_waiting.back().isBracket)
            return;
        auto const value = m_waiting.back().left;
        m_waiting.pop_back();
        Push(value, operation, hasPrecedence);
    }
    bool IsWaiting() const { return !m_waiting.empty() && !m_waiting.back().isBracket; }
    T Waiting() const { return m_waiting.back().left; }
    void Open() { m_waiting.push_back({ {}, Binary::Add, true }); }
    int Brackets() const
    {
        int count = 0;
        for (auto const& item : m_waiting)
            count += item.isBracket;
        return count;
    }
    std::optional<T> Close(T value)
    {
        while (!m_waiting.empty()) {
            auto const item = m_waiting.back();
            m_waiting.pop_back();
            if (item.isBracket)
                return value;
            auto const result = m_compute(item.left, item.operation, value);
            if (!result)
                return {};
            value = *result;
        }
        return value;
    }
    std::optional<T> Finish(T value)
    {
        std::optional<T> result = value;
        while (result && !m_waiting.empty())
            result = Close(*result);
        return result;
    }
    void Clear() { m_waiting.clear(); }

private:
    struct Item {
        T left;
        Binary operation;
        bool isBracket;
    };
    static int Rank(Binary operation)
    {
        switch (operation) {
        case Binary::Or:
            return 0;
        case Binary::Xor:
            return 1;
        case Binary::And:
            return 2;
        case Binary::Add:
        case Binary::Subtract:
            return 4;
        case Binary::ShiftLeft:
        case Binary::ShiftRight:
            return 3;
        case Binary::Multiply:
        case Binary::Divide:
        case Binary::Modulo:
            return 5;
        case Binary::Power:
        case Binary::Root:
            return 6;
        }
        return 0;
    }
    Compute m_compute;
    std::vector<Item> m_waiting;
};

std::optional<Number> ComputeReal(Number, Binary, Number);
std::optional<std::int64_t> ComputeWhole(std::int64_t, Binary, std::int64_t, int bits);

// Of a list of numbers
struct Statistics {
    int count { 0 };
    Number sum { 0 };
    Number squares { 0 };
    std::optional<Number> Mean() const;
    std::optional<Number> MeanOfSquares() const;
    std::optional<Number> Deviation(bool ofSample) const;
};
Statistics Summarize(std::span<Number const>);

// "Unit conversion": how many of the first unit of its kind one of them is
struct Unit {
    char const* name;
    Number factor;
    Number offset { 0 }; // only for temperatures, before the factor
};
struct UnitKind {
    char const* name;
    std::vector<Unit> units;
};
std::span<UnitKind const> UnitKinds();
Number Convert(Number, Unit const& from, Unit const& to);

// The worksheets. All of them give nothing if the values make no sense.
struct Loan {
    Number present { 0 }; // what it is about
    Number later { 0 };   // what is left at the end
    Number payments { 0 };
    Number rate { 0 };    // for each payment, 0.01 for one percent
};
std::optional<Number> PaymentOf(Loan const&);
std::optional<Number> PresentOf(Loan const&, Number payment);
std::optional<Number> LaterOf(Loan const&, Number payment);
std::optional<Number> CountOf(Loan const&, Number payment);

}

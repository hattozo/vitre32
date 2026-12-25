/*
 * Copyright (c) 2019-2020, Sergey Bugaev <bugaevc@serenityos.org>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2021, Max Wipfli <mail@maxwipfli.ch>
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */
#include "Calculator.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace Vitre {

static constexpr std::size_t s_longestEntry = 18; // what a Number holds exactly

static bool IsBinary(Calculator::Operation operation)
{
    using enum Calculator::Operation;
    return operation == Add || operation == Subtract || operation == Multiply || operation == Divide || operation == Power;
}

void Calculator::Digit(int digit)
{
    if (m_typed.size() >= s_longestEntry)
        return;
    if (m_typed == "0")
        m_typed.clear();
    m_typed += char('0' + digit);
}

void Calculator::DecimalPoint()
{
    if (m_typed.empty())
        m_typed = "0";
    if (m_typed.find('.') == std::string::npos)
        m_typed += '.';
}

void Calculator::Backspace()
{
    // A result goes as a whole.
    if (!m_typed.empty())
        m_typed.pop_back();
    if (m_typed.empty())
        m_typed = "0";
}

void Calculator::Enter(Number value)
{
    m_typed.clear();
    m_shown = value;
    m_entered = true;
}

void Calculator::ClearEntry()
{
    m_typed.clear();
    m_shown = 0;
    m_entered = false;
}

void Calculator::Clear()
{
    ClearEntry();
    ClearOperation();
    m_current = 0;
    m_previousOperation = Operation::None;
}

Number Calculator::Value() const { return m_typed.empty() ? m_shown : std::strtold(m_typed.c_str(), nullptr); }

void Calculator::Perform(Operation operation)
{
    auto const result = !m_typed.empty() || m_entered ? WithArgument(operation, Value()) : WithoutArgument(operation);
    if (!result)
        return;
    m_typed.clear();
    m_entered = false;
    m_shown = *result;
    if (!std::isfinite(m_shown)) {
        m_error = true;
        m_shown = 0;
        m_current = 0;
    }
}

void Calculator::Apply(std::function<Number(Number)> const& function)
{
    auto const result = function(!m_typed.empty() || m_entered ? Value() : m_current);
    m_typed.clear();
    m_entered = false;
    m_error = !std::isfinite(result);
    m_shown = m_current = m_error ? 0 : result;
}

std::optional<Number> Calculator::WithArgument(Operation operation, Number argument)
{
    // Such as 2+3%, which is 2.06
    if (m_operation != Operation::None && operation == Operation::Percent) {
        argument = m_left * argument / 100;
        operation = Operation::None;
    }
    if (operation != Operation::None)
        m_error = false;

    switch (operation) {
    case Operation::None:
        m_current = argument;
        break;
    case Operation::Add:
    case Operation::Subtract:
    case Operation::Multiply:
    case Operation::Divide:
    case Operation::Power:
        // 1+2+3= is the same as 1+2=+3=
        if (m_operation != Operation::None)
            argument = FinishBinary(m_left, m_operation, argument);
        m_left = argument;
        m_operation = operation;
        m_current = argument;
        break;
    case Operation::Sqrt:
        m_error = argument < 0;
        m_current = m_error ? argument : std::sqrt(argument);
        break;
    case Operation::Inverse:
        m_error = argument == 0;
        m_current = m_error ? argument : 1 / argument;
        break;
    case Operation::Percent:
        m_current = argument / 100;
        break;
    case Operation::ToggleSign:
        m_current = -argument;
        break;
    case Operation::MemClear:
        m_memory = 0;
        m_current = argument;
        break;
    case Operation::MemRecall:
        m_current = m_memory;
        break;
    case Operation::MemSave:
        m_memory = argument;
        m_current = argument;
        break;
    case Operation::MemAdd:
        m_memory += argument;
        m_current = m_memory;
        break;
    case Operation::Equals:
        if (m_operation != Operation::None)
            argument = FinishBinary(m_left, m_operation, argument);
        m_current = argument;
        break;
    }
    return m_current;
}

std::optional<Number> Calculator::WithoutArgument(Operation operation)
{
    // The user changed their mind about which one.
    if (m_operation != Operation::None && IsBinary(operation)) {
        m_operation = operation;
        return {};
    }
    // Pressing = again repeats the last step.
    if (m_operation == Operation::None && IsBinary(m_previousOperation) && operation == Operation::Equals) {
        m_current = FinishBinary(m_current, m_previousOperation, m_previousRight);
        return m_current;
    }
    return WithArgument(operation, m_current);
}

Number Calculator::FinishBinary(Number left, Operation operation, Number right)
{
    m_previousRight = right;
    m_previousOperation = operation;
    ClearOperation();
    switch (operation) {
    case Operation::Add:
        return left + right;
    case Operation::Subtract:
        return left - right;
    case Operation::Multiply:
        return left * right;
    case Operation::Power:
        return std::pow(left, right); // Perform() finds errors
    default:
        m_error = right == 0;
        return m_error ? 0 : left / right;
    }
}

void Calculator::ClearOperation()
{
    m_operation = Operation::None;
    m_left = 0;
    m_error = false;
}

void Calculator::SetDigits(int digits) { m_digits = std::clamp(digits, 0, MaxDigits); }

void Calculator::Shrink()
{
    Number const factor = std::pow(Number(10), m_digits);
    if (Number const rounded = std::round(Value() * factor) / factor; std::isfinite(rounded))
        Enter(rounded);
}

std::string Calculator::Display() const
{
    if (!m_typed.empty())
        return m_typed;
    char buffer[64];
    // Further digits would be made up.
    if (std::fabs(m_shown) >= 1e19L) {
        std::snprintf(buffer, sizeof(buffer), "%.*Lg", 18, m_shown);
        return buffer;
    }
    std::snprintf(buffer, sizeof(buffer), "%.*Lf", m_digits, m_shown);
    std::string text = buffer;
    if (text.find('.') != std::string::npos) {
        text.erase(text.find_last_not_of('0') + 1);
        if (text.back() == '.')
            text.pop_back();
    }
    return text == "-0" ? "0" : text;
}

}

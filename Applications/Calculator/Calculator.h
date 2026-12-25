/*
 * Copyright (c) 2019-2020, Sergey Bugaev <bugaevc@serenityos.org>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */
#pragma once

#include <functional>
#include <optional>
#include <string>

namespace Vitre {

using Number = long double;

// What the keys of a simple calculator do, as in SerenityOS's, and the
// functions of a scientific one.
class Calculator final {
public:
    enum class Operation { None, Add, Subtract, Multiply, Divide, Sqrt, Inverse, Percent, ToggleSign, MemClear, MemRecall, MemSave, MemAdd, Equals, Power };

    // Typing
    void Digit(int);
    void DecimalPoint();
    void Backspace();
    void Enter(Number); // as if it had been typed
    void ClearEntry();
    void Clear();

    void Perform(Operation);
    // Replaces the shown number by the function's result, which is an error
    // unless it is finite.
    void Apply(std::function<Number(Number)> const&);

    std::string Display() const;
    bool HasError() const { return m_error; }
    // How many digits after the point results have.
    void SetDigits(int);
    int Digits() const { return m_digits; }
    void Shrink(); // drops the digits that are not shown

    static constexpr int MaxDigits = 15;

private:
    std::optional<Number> WithArgument(Operation, Number);
    std::optional<Number> WithoutArgument(Operation);
    Number FinishBinary(Number left, Operation, Number right);
    void ClearOperation();
    Number Value() const;

    std::string m_typed; // empty while a result is shown
    bool m_entered { false }; // the shown number counts as typed
    Number m_shown { 0 };
    int m_digits { 2 };

    Number m_current { 0 };
    Operation m_operation { Operation::None };
    Number m_left { 0 };
    Operation m_previousOperation { Operation::None };
    Number m_previousRight { 0 };
    Number m_memory { 0 };
    bool m_error { false };
};

}

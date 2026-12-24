// SPDX-License-Identifier: BSD-2-Clause
#include "Calculator.h"
#include "TestHarness.h"

#include <cmath>

#include <string_view>

using Vitre::Calculator;

// Presses keys: digits and . + - * / = as labelled, % percent, s sqrt, i 1/x,
// n +/-, S MS, R MR, M M+, X MC, b Backspace, c CE, C C.
static std::string Press(Calculator& calculator, std::string_view keys)
{
    using O = Calculator::Operation;
    for (char key : keys) {
        if (key >= '0' && key <= '9') {
            calculator.Digit(key - '0');
            continue;
        }
        switch (key) {
        case '.': calculator.DecimalPoint(); break;
        case 'b': calculator.Backspace(); break;
        case 'c': calculator.ClearEntry(); break;
        case 'C': calculator.Clear(); break;
        case '+': calculator.Perform(O::Add); break;
        case '-': calculator.Perform(O::Subtract); break;
        case '*': calculator.Perform(O::Multiply); break;
        case '/': calculator.Perform(O::Divide); break;
        case '=': calculator.Perform(O::Equals); break;
        case '%': calculator.Perform(O::Percent); break;
        case 's': calculator.Perform(O::Sqrt); break;
        case 'i': calculator.Perform(O::Inverse); break;
        case 'n': calculator.Perform(O::ToggleSign); break;
        case 'S': calculator.Perform(O::MemSave); break;
        case 'R': calculator.Perform(O::MemRecall); break;
        case 'M': calculator.Perform(O::MemAdd); break;
        case 'X': calculator.Perform(O::MemClear); break;
        }
    }
    return calculator.Display();
}

static std::string Result(std::string_view keys, int digits = 2)
{
    Calculator calculator;
    calculator.SetDigits(digits);
    auto const shown = Press(calculator, keys);
    return shown + (calculator.HasError() ? "E" : "");
}

TEST(Typing)
{
    CHECK(Result("") == "0");
    CHECK(Result("007") == "7");
    CHECK(Result("1.50") == "1.50");
    CHECK(Result("..5") == "0.5");
    CHECK(Result("12b") == "1");
    CHECK(Result("12bbb3") == "3");
    CHECK(Result("5+7c") == "0");
    CHECK(Result("5+7c2=") == "7");
}

TEST(Arithmetic)
{
    CHECK(Result("1+2+3=") == "6");
    CHECK(Result("2+3*4=") == "20"); // one after the other
    CHECK(Result("0.1+0.2=", 15) == "0.3");
    CHECK(Result("1-3=") == "-2");
    CHECK(Result("2/3=") == "0.67");
    CHECK(Result("2/3=", 0) == "1");
    CHECK(Result("8+-3=") == "5"); // the second operation counts
    CHECK(Result("5+3===") == "14");
    CHECK(Result("999999999999999999+1=") == "1000000000000000000");
}

TEST(Functions)
{
    CHECK(Result("16s") == "4");
    CHECK(Result("4i") == "0.25");
    CHECK(Result("50%") == "0.5");
    CHECK(Result("2+3%=") == "2.06");
    CHECK(Result("5n") == "-5");
    CHECK(Result("0n") == "0");
    CHECK(Result("5S3M") == "8");
    CHECK(Result("5SC7+R=") == "12");
    CHECK(Result("5SX3+R=") == "3");
}

TEST(Errors)
{
    CHECK(Result("5/0=") == "0E");
    CHECK(Result("0i") == "0E");
    CHECK(Result("4ns") == "-4E");
    CHECK(Result("5/0=C") == "0");
    CHECK(Result("5/0=2+2=") == "4");
}

TEST(ScientificFunctions)
{
    using O = Calculator::Operation;
    Calculator c;
    c.SetDigits(6);
    c.Digit(2);
    c.Perform(O::Power);
    c.Digit(8);
    c.Perform(O::Equals);
    CHECK(c.Display() == "256");
    c.Clear();
    c.Digit(1);
    c.Perform(O::Add);
    c.Digit(3);
    c.Apply([](Vitre::Number x) { return x * x; });
    c.Perform(O::Equals);
    CHECK(c.Display() == "10");
    c.Apply([](Vitre::Number) { return std::nanl(""); });
    CHECK(c.HasError());
}

TEST(Shrinking)
{
    Calculator calculator;
    Press(calculator, "2/3=");
    calculator.Shrink();
    calculator.SetDigits(6);
    CHECK(calculator.Display() == "0.67");
}

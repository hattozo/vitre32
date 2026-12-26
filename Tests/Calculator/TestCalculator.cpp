// SPDX-License-Identifier: BSD-2-Clause
#include "Calculator.h"
#include "SevenEngine.h"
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
// The Calculator of Windows 7

TEST(OrderOfOperations)
{
    using namespace Vitre;
    Chain<Number> chain(ComputeReal);
    // 2 + 3 * 4 = 14, and 20 without precedence
    CHECK(*chain.Push(2, Binary::Add, true) == 2);
    CHECK(*chain.Push(3, Binary::Multiply, true) == 3);
    CHECK(*chain.Finish(4) == 14);
    chain.Clear();
    chain.Push(2, Binary::Add, false);
    CHECK(*chain.Push(3, Binary::Multiply, false) == 5);
    CHECK(*chain.Finish(4) == 20);
    // (2 + 3) * (4 - 1)
    chain.Clear();
    chain.Open();
    chain.Push(2, Binary::Add, true);
    CHECK(*chain.Close(3) == 5);
    chain.Push(5, Binary::Multiply, true);
    chain.Open();
    chain.Push(4, Binary::Subtract, true);
    CHECK(chain.Brackets() == 1);
    CHECK(*chain.Finish(1) == 15);
    // Another operator instead of the last
    chain.Clear();
    chain.Push(8, Binary::Add, true);
    chain.Replace(Binary::Divide, true);
    CHECK(*chain.Finish(2) == 4);
    chain.Push(1, Binary::Divide, true);
    CHECK(!chain.Finish(0));
}

TEST(WholeNumbers)
{
    using namespace Vitre;
    CHECK(FitInto(255, 8) == -1);
    CHECK(FitInto(128, 8) == -128);
    CHECK(InBase(-1, 16, 8) == "FF");
    CHECK(InBase(-1, 16, 64) == "FFFFFFFFFFFFFFFF");
    CHECK(InBase(-1, 10, 16) == "-1");
    CHECK(InBase(0, 2, 32) == "0");
    CHECK(*FromBase("ff", 16, 8) == -1);
    CHECK(!FromBase("100", 16, 8));
    CHECK(!FromBase("128", 10, 8));
    CHECK(*FromBase("-128", 10, 8) == -128);
    CHECK(!FromBase("9", 8, 64));
    CHECK(!FromBase("", 10, 64));
    CHECK(!FromBase("18446744073709551616", 10, 64));
    CHECK(*FromBase("-9223372036854775808", 10, 64) == INT64_MIN);
    CHECK(Rotate(1, 8, false) == -128);
    CHECK(Rotate(-128, 8, true) == 1);
    CHECK(*ComputeWhole(INT64_MIN, Binary::Divide, -1, 64) == INT64_MIN);
    CHECK(*ComputeWhole(INT64_MIN, Binary::Modulo, -1, 64) == 0);
    CHECK(!ComputeWhole(1, Binary::Divide, 0, 64));
    CHECK(*ComputeWhole(100, Binary::Add, 100, 8) == -56);
    CHECK(*ComputeWhole(1, Binary::ShiftLeft, 64, 64) == 0);
    CHECK(*ComputeWhole(-8, Binary::ShiftRight, 1, 64) == -4);
}

TEST(ListsUnitsAndLoans)
{
    using namespace Vitre;
    auto const near = [](Number a, Number b) { return std::abs(a - b) < 1e-6L * std::max(Number(1), std::abs(b)); };
    Number const values[] = { 2, 4, 4, 4, 5, 5, 7, 9 };
    auto const all = Summarize(values);
    CHECK(all.sum == 40 && near(*all.Mean(), 5) && near(*all.Deviation(false), 2) && near(*all.Deviation(true), 2.138089935L));
    CHECK(!Summarize({}).Mean() && !Summarize(std::span(values, 1)).Deviation(true));
    auto const convert = [](char const* kind, char const* from, char const* to, Number value) {
        for (auto const& one : UnitKinds()) {
            if (std::string(one.name) != kind)
                continue;
            Unit const* a = nullptr;
            Unit const* b = nullptr;
            for (auto const& unit : one.units) {
                if (std::string(unit.name) == from)
                    a = &unit;
                if (std::string(unit.name) == to)
                    b = &unit;
            }
            if (a && b)
                return Convert(value, *a, *b);
        }
        return std::nanl("");
    };
    CHECK(near(convert("Temperature", "Degrees Celsius", "Degrees Fahrenheit", 100), 212));
    CHECK(near(convert("Temperature", "Degrees Fahrenheit", "Kelvin", 32), 273.15L));
    CHECK(near(convert("Length", "Mile", "Kilometers", 1), 1.609344L));
    CHECK(near(convert("Angle", "Degree", "Radian", 180), 3.14159265L));
    // 200000 over 30 years at 6 %
    Loan loan { 200000, 0, 360, 0.005L };
    CHECK(near(*PaymentOf(loan), 1199.101050L));
    CHECK(near(*PresentOf(loan, 1199.1010503L), 200000));
    CHECK(near(*CountOf(loan, 1199.1010503L), 360));
    CHECK(!CountOf(loan, 900)); // It never ends.
    loan.rate = 0;
    CHECK(near(*PaymentOf(loan), 200000 / 360.0L));
    loan = { 20000, 8000, 36, 0.01L };
    CHECK(near(*LaterOf(loan, *PaymentOf(loan)), 8000));
}


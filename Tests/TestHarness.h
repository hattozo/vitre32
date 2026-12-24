// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <iostream>
#include <vector>

// A minimal harness, so that the Qt-free libraries have Qt-free tests.
namespace Serene::Test {

struct Case {
    char const* name;
    void (*run)();
};

inline std::vector<Case>& Cases()
{
    static std::vector<Case> cases;
    return cases;
}

inline int failures = 0;

struct Register {
    Register(char const* name, void (*run)()) { Cases().push_back({ name, run }); }
};

inline int RunAll()
{
    for (auto const& test : Cases()) {
        int const before = failures;
        test.run();
        std::cout << (failures == before ? "ok    " : "FAIL  ") << test.name << '\n';
    }
    return failures ? 1 : 0;
}

}

#define TEST(name)                                                     \
    static void name();                                                \
    static ::Serene::Test::Register const s_register_##name(#name, name); \
    static void name()

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        if (!(condition)) {                                                              \
            ++::Serene::Test::failures;                                                  \
            std::cerr << __FILE__ << ':' << __LINE__ << ": failed: " #condition << '\n'; \
        }                                                                                \
    } while (0)

#ifndef SERENE_TEST_OWN_MAIN
int main() { return Serene::Test::RunAll(); }
#endif

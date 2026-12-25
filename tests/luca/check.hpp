#pragma once

// The checks the Luca System tests share. Each area has a file of its own (tests/luca/<area>_tests.cpp) with one
// function; main.cpp calls them all. The data in them is made up here.

#include <cstdio>
#include <exception>

namespace luca_tests {

inline int failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++luca_tests::failures;                                     \
        }                                                               \
    } while (0)

#define CHECK_EQ(a, b)                                                         \
    do {                                                                       \
        if (!((a) == (b))) {                                                   \
            std::printf("FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b); \
            ++luca_tests::failures;                                            \
        }                                                                      \
    } while (0)

template <typename F>
bool throws(F f) {
    try {
        f();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

}  // namespace luca_tests

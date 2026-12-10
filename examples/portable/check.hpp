// SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <cstdlib>
inline void require(bool condition, const char* expression, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        std::exit(EXIT_FAILURE);
    }
}
#define REQUIRE(expression) require((expression), #expression, __LINE__)

// SPDX-License-Identifier: MIT
#include "format.hpp"

#include <cassert>
#include <cstring>
#include <limits>
int main()
{
    h743_profile::line output;
    output.text("sample");
    output.number("max", std::numeric_limits<std::uint64_t>::max());
    output.number("zero", 0);
    output.native_load(-1);
    assert(output.good);
    assert(std::strcmp(output.bytes,
                       "sample max=18446744073709551615 zero=0 native_load_permille=-1") == 0);
    while (output.good)
        output.character('x');
    assert(output.size == sizeof(output.bytes) - 1);
    assert(output.bytes[output.size] == '\0');
    output.number("ignored", 0);
    assert(output.size == sizeof(output.bytes) - 1);
}

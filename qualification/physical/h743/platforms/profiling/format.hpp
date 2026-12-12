// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
namespace h743_profile
{
struct line
{
    char bytes[1024]{};
    std::size_t size{};
    bool good{true};
    void character(char value)
    {
        if (size + 1 >= sizeof(bytes))
        {
            good = false;
            return;
        }
        bytes[size++] = value;
        bytes[size] = '\0';
    }
    void text(const char* value)
    {
        while (*value)
            character(*value++);
    }
    void number(const char* name, std::uint64_t value)
    {
        text(" ");
        text(name);
        character('=');
        char digits[20];
        unsigned count = 0;
        do
        {
            digits[count++] = static_cast<char>('0' + value % 10);
            value /= 10;
        } while (value);
        while (count)
            character(digits[--count]);
    }
    void native_load(int value)
    {
        if (value < 0)
            text(" native_load_permille=-1");
        else
            number("native_load_permille", static_cast<unsigned>(value));
    }
};
} // namespace h743_profile

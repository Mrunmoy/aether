// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>
namespace aether::transports::detail
{
inline bool valid_capacity(std::uint32_t value) noexcept
{
    return value != 0 && value <= 65536 && (value & (value - 1)) == 0;
}
inline bool valid_name(std::string_view value) noexcept
{
    if (value.empty() || value.size() > 48)
    {
        return false;
    }
    for (char c : value)
    {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '.'))
        {
            return false;
        }
    }
    return true;
}
inline void put(std::uint8_t* bytes, std::uint64_t value, std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; ++i)
    {
        bytes[i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}
inline std::uint64_t get(const std::uint8_t* bytes, std::size_t count) noexcept
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        value |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
    }
    return value;
}
} // namespace aether::transports::detail

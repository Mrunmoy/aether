// SPDX-License-Identifier: MIT
#include "aether/core/wire.hpp"

#include <limits>

namespace aether::core
{
namespace
{
constexpr std::uint8_t k_magic[4] = {'A', 'T', 'H', 'R'};

bool valid_kind(wire_kind kind) noexcept
{
    const auto value = static_cast<std::uint8_t>(kind);
    return value >= 1 && value <= 5;
}

void put(std::span<std::uint8_t> output, std::size_t offset, std::uint64_t value,
         std::size_t width) noexcept
{
    for (std::size_t i = 0; i < width; ++i)
    {
        output[offset + i] = static_cast<std::uint8_t>(value & 255U);
        value >>= 8;
    }
}

std::uint64_t get(std::span<const std::uint8_t> input, std::size_t offset,
                  std::size_t width) noexcept
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < width; ++i)
    {
        value |= static_cast<std::uint64_t>(input[offset + i]) << (8 * i);
    }
    return value;
}

std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept
{
    std::uint32_t value = 0xffffffffU;
    for (const auto byte : bytes)
    {
        value ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit)
        {
            value = (value >> 1) ^ ((value & 1U) != 0U ? 0xedb88320U : 0U);
        }
    }
    return value ^ 0xffffffffU;
}

bool overlaps(std::span<const std::uint8_t> input, std::span<std::uint8_t> output) noexcept
{
    if (input.empty() || output.empty())
    {
        return false;
    }
    const auto source = reinterpret_cast<std::uintptr_t>(input.data());
    const auto destination = reinterpret_cast<std::uintptr_t>(output.data());
    return source >= destination ? source - destination < output.size()
                                 : destination - source < input.size();
}
} // namespace

wire_encode_result encode_wire(wire_metadata metadata, std::span<const std::uint8_t> payload,
                               std::span<std::uint8_t> output, std::uint32_t max_payload) noexcept
{
    if (!valid_kind(metadata.kind) || metadata.generation == 0 ||
        (!payload.empty() && payload.data() == nullptr) ||
        (!output.empty() && output.data() == nullptr) || overlaps(payload, output))
    {
        return {wire_status::invalid_argument};
    }
    if (payload.size() > max_payload ||
        payload.size() > std::numeric_limits<std::size_t>::max() - k_wire_overhead)
    {
        return {wire_status::payload_limit};
    }
    const auto size = k_wire_overhead + payload.size();
    if (output.size() < size)
    {
        return {wire_status::insufficient_capacity};
    }
    for (std::size_t i = 0; i < 4; ++i)
    {
        output[i] = k_magic[i];
    }
    output[4] = k_wire_version;
    output[5] = static_cast<std::uint8_t>(metadata.kind);
    output[6] = 0;
    output[7] = 0;
    put(output, 8, metadata.generation, 8);
    put(output, 16, metadata.correlation, 8);
    put(output, 24, metadata.contract_id, 4);
    put(output, 28, payload.size(), 4);
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        output[k_wire_header_size + i] = payload[i];
    }
    put(output, size - 4, crc32(output.first(size - 4)), 4);
    return {wire_status::ok, size};
}

wire_decode_result decode_wire(std::span<const std::uint8_t> input,
                               std::uint32_t max_payload) noexcept
{
    if (!input.empty() && input.data() == nullptr)
    {
        return {wire_status::invalid_argument};
    }
    if (input.size() < k_wire_header_size)
    {
        return {wire_status::incomplete};
    }
    for (std::size_t i = 0; i < 4; ++i)
    {
        if (input[i] != k_magic[i])
        {
            return {wire_status::malformed};
        }
    }
    if (input[4] != k_wire_version)
    {
        return {wire_status::unsupported_version};
    }
    const auto kind = static_cast<wire_kind>(input[5]);
    const auto generation = get(input, 8, 8);
    if (!valid_kind(kind) || input[6] != 0 || input[7] != 0 || generation == 0)
    {
        return {wire_status::malformed};
    }
    const auto length = get(input, 28, 4);
    if (length > max_payload || length > std::numeric_limits<std::size_t>::max() - k_wire_overhead)
    {
        return {wire_status::payload_limit};
    }
    const auto size = k_wire_overhead + static_cast<std::size_t>(length);
    if (input.size() < size)
    {
        return {wire_status::incomplete};
    }
    if (get(input, size - 4, 4) != crc32(input.first(size - 4)))
    {
        return {wire_status::integrity_failure};
    }
    return {wire_status::ok,
            {kind, generation, get(input, 16, 8), static_cast<std::uint32_t>(get(input, 24, 4))},
            input.subspan(k_wire_header_size, static_cast<std::size_t>(length)),
            size};
}
} // namespace aether::core

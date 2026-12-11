// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace aether::core
{
inline constexpr std::size_t k_wire_header_size = 32;
inline constexpr std::size_t k_wire_overhead = 36;
inline constexpr std::uint8_t k_wire_version = 1;

enum class wire_kind : std::uint8_t
{
    message = 1,
    notification = 2,
    request = 3,
    response = 4,
    cancellation = 5
};

enum class wire_status
{
    ok,
    invalid_argument,
    insufficient_capacity,
    incomplete,
    malformed,
    unsupported_version,
    integrity_failure,
    payload_limit
};

struct wire_metadata
{
    wire_kind kind{wire_kind::message};
    std::uint64_t generation{};
    std::uint64_t correlation{};
    std::uint32_t contract_id{};
};

struct wire_encode_result
{
    wire_status status;
    std::size_t size{};
};

/// Payload borrows input storage until the caller changes or releases that storage.
/// Failed decoding always returns empty metadata and payload with consumed == 0.
struct wire_decode_result
{
    wire_status status;
    wire_metadata metadata{};
    std::span<const std::uint8_t> payload{};
    std::size_t consumed{};
};

/// Encodes one complete envelope. Rejection leaves output unchanged. Output and
/// payload must not overlap; this is checked. No allocation or native ABI encoding.
[[nodiscard]] wire_encode_result encode_wire(wire_metadata metadata,
                                             std::span<const std::uint8_t> payload,
                                             std::span<std::uint8_t> output,
                                             std::uint32_t max_payload) noexcept;

/// Validates one envelope and borrows its payload; trailing bytes are unconsumed.
/// max_payload bounds both accepted storage and the CRC verification work.
/// Input must remain stable throughout decoding and use of the returned view.
[[nodiscard]] wire_decode_result decode_wire(std::span<const std::uint8_t> input,
                                             std::uint32_t max_payload) noexcept;
} // namespace aether::core

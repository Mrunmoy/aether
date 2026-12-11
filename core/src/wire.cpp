// SPDX-License-Identifier: MIT
#include "aether/core/wire.hpp"

#include "aether/wire.h"

namespace aether::core
{
namespace
{
static_assert(k_wire_header_size == AETHER_WIRE_HEADER_SIZE);
static_assert(k_wire_overhead == AETHER_WIRE_OVERHEAD);
static_assert(k_wire_version == AETHER_WIRE_VERSION);
static_assert(static_cast<int>(wire_kind::message) == AETHER_WIRE_MESSAGE);
static_assert(static_cast<int>(wire_kind::notification) == AETHER_WIRE_NOTIFICATION);
static_assert(static_cast<int>(wire_kind::request) == AETHER_WIRE_REQUEST);
static_assert(static_cast<int>(wire_kind::response) == AETHER_WIRE_RESPONSE);
static_assert(static_cast<int>(wire_kind::cancellation) == AETHER_WIRE_CANCELLATION);
static_assert(static_cast<int>(wire_status::ok) == AETHER_WIRE_OK);
static_assert(static_cast<int>(wire_status::invalid_argument) == AETHER_WIRE_INVALID_ARGUMENT);
static_assert(static_cast<int>(wire_status::insufficient_capacity) ==
              AETHER_WIRE_INSUFFICIENT_CAPACITY);
static_assert(static_cast<int>(wire_status::incomplete) == AETHER_WIRE_INCOMPLETE);
static_assert(static_cast<int>(wire_status::malformed) == AETHER_WIRE_MALFORMED);
static_assert(static_cast<int>(wire_status::unsupported_version) ==
              AETHER_WIRE_UNSUPPORTED_VERSION);
static_assert(static_cast<int>(wire_status::integrity_failure) == AETHER_WIRE_INTEGRITY_FAILURE);
static_assert(static_cast<int>(wire_status::payload_limit) == AETHER_WIRE_PAYLOAD_LIMIT);
} // namespace

wire_encode_result encode_wire(wire_metadata metadata, std::span<const std::uint8_t> payload,
                               std::span<std::uint8_t> output, std::uint32_t max_payload) noexcept
{
    const aether_wire_metadata native{static_cast<aether_wire_kind>(metadata.kind),
                                      metadata.generation, metadata.correlation,
                                      metadata.contract_id};
    const auto result = aether_wire_encode(native, payload.data(), payload.size(), output.data(),
                                           output.size(), max_payload);
    return {static_cast<wire_status>(result.status), result.size};
}

wire_decode_result decode_wire(std::span<const std::uint8_t> input,
                               std::uint32_t max_payload) noexcept
{
    const auto result = aether_wire_decode(input.data(), input.size(), max_payload);
    const auto status = static_cast<wire_status>(result.status);
    if (status != wire_status::ok)
    {
        // Preserve the C++ API's default metadata and empty view on rejection.
        return {status};
    }
    return {status,
            {static_cast<wire_kind>(result.metadata.kind), result.metadata.generation,
             result.metadata.correlation, result.metadata.contract_id},
            {result.payload, result.payload_size},
            result.consumed};
}
} // namespace aether::core

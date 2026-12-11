// SPDX-License-Identifier: MIT
#include "aether/core/stream.hpp"

namespace aether::core
{
namespace
{
static_assert(static_cast<int>(stream_status::progress) == AETHER_STREAM_PROGRESS);
static_assert(static_cast<int>(stream_status::frame_ready) == AETHER_STREAM_FRAME_READY);
static_assert(static_cast<int>(stream_status::invalid_argument) == AETHER_STREAM_INVALID_ARGUMENT);
static_assert(static_cast<int>(stream_status::no_frame) == AETHER_STREAM_NO_FRAME);
static_assert(static_cast<int>(wire_kind::message) == AETHER_WIRE_MESSAGE);
static_assert(static_cast<int>(wire_kind::notification) == AETHER_WIRE_NOTIFICATION);
static_assert(static_cast<int>(wire_kind::request) == AETHER_WIRE_REQUEST);
static_assert(static_cast<int>(wire_kind::response) == AETHER_WIRE_RESPONSE);
static_assert(static_cast<int>(wire_kind::cancellation) == AETHER_WIRE_CANCELLATION);

wire_status convert_status(aether_wire_status status) noexcept
{
    switch (status)
    {
        case AETHER_WIRE_OK: return wire_status::ok;
        case AETHER_WIRE_INVALID_ARGUMENT: return wire_status::invalid_argument;
        case AETHER_WIRE_INSUFFICIENT_CAPACITY: return wire_status::insufficient_capacity;
        case AETHER_WIRE_INCOMPLETE: return wire_status::incomplete;
        case AETHER_WIRE_MALFORMED: return wire_status::malformed;
        case AETHER_WIRE_UNSUPPORTED_VERSION: return wire_status::unsupported_version;
        case AETHER_WIRE_INTEGRITY_FAILURE: return wire_status::integrity_failure;
        case AETHER_WIRE_PAYLOAD_LIMIT: return wire_status::payload_limit;
    }
    return wire_status::malformed;
}

wire_decode_result convert_frame(const aether_wire_decode_result& result) noexcept
{
    const auto status = convert_status(result.status);
    if (status != wire_status::ok)
    {
        return {status};
    }
    return {status,
            {static_cast<wire_kind>(result.metadata.kind), result.metadata.generation,
             result.metadata.correlation, result.metadata.contract_id},
            {result.payload, result.payload_size},
            result.consumed};
}
} // namespace

stream_decoder::stream_decoder(std::span<std::uint8_t> storage, std::uint32_t max_payload) noexcept
    : m_valid(aether_stream_init(&m_state, storage.data(), storage.size(), max_payload) ==
              AETHER_STREAM_PROGRESS)
{
}

stream_result stream_decoder::feed(std::span<const std::uint8_t> input,
                                   std::size_t byte_budget) noexcept
{
    if (!m_valid)
    {
        return {stream_status::invalid_argument};
    }
    const auto result = aether_stream_feed(&m_state, input.data(), input.size(), byte_budget);
    return {static_cast<stream_status>(result.status), result.consumed, result.rejected,
            convert_frame(result.frame)};
}

stream_status stream_decoder::consume() noexcept
{
    return m_valid ? static_cast<stream_status>(aether_stream_consume(&m_state))
                   : stream_status::invalid_argument;
}

stream_status stream_decoder::reset() noexcept
{
    return m_valid ? static_cast<stream_status>(aether_stream_reset(&m_state))
                   : stream_status::invalid_argument;
}

std::size_t stream_decoder::buffered() const noexcept
{
    return m_valid ? aether_stream_buffered(&m_state) : 0;
}
} // namespace aether::core

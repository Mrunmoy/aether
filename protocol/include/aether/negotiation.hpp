// SPDX-License-Identifier: MIT
#pragma once
#include "aether/negotiation.h"

#include <cstdint>
#include <span>

namespace aether::protocol
{
[[nodiscard]] inline aether_negotiation_encode_result
encode_offer(aether_negotiation_offer offer, std::span<std::uint8_t> output) noexcept
{
    return aether_negotiation_encode_offer(offer, output.data(), output.size());
}
[[nodiscard]] inline aether_negotiation_offer_result
decode_offer(std::span<const std::uint8_t> input) noexcept
{
    return aether_negotiation_decode_offer(input.data(), input.size());
}
[[nodiscard]] inline aether_negotiation_result select(aether_negotiation_offer offer,
                                                      std::uint32_t local_max_payload) noexcept
{
    return aether_negotiation_select(offer, local_max_payload);
}
[[nodiscard]] inline aether_negotiation_encode_result
encode_ack(aether_negotiation_result agreement, std::span<std::uint8_t> output) noexcept
{
    return aether_negotiation_encode_ack(agreement, output.data(), output.size());
}
[[nodiscard]] inline aether_negotiation_result
decode_ack(aether_negotiation_offer original, std::span<const std::uint8_t> input) noexcept
{
    return aether_negotiation_decode_ack(original, input.data(), input.size());
}
[[nodiscard]] inline aether_negotiation_result
decode_response(aether_negotiation_offer original, std::uint32_t remote_status,
                std::span<const std::uint8_t> payload) noexcept
{
    return aether_negotiation_decode_response(original, remote_status, payload.data(),
                                              payload.size());
}
} // namespace aether::protocol

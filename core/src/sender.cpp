// SPDX-License-Identifier: MIT
#include "aether/core/sender.hpp"

namespace aether::core
{
namespace
{
std::uint64_t channel_generation(void* context) noexcept
{
    return static_cast<channel*>(context)->generation();
}

error channel_send(void* context, std::uint64_t generation, std::uint32_t contract_id,
                   std::span<const std::uint8_t> payload) noexcept
{
    return static_cast<channel*>(context)->send(generation, contract_id, payload);
}
} // namespace

bool message_sender::valid() const noexcept
{
    return generation_callback != nullptr && send_callback != nullptr;
}

std::uint64_t message_sender::generation() const noexcept
{
    return valid() ? generation_callback(context) : 0;
}

error message_sender::send(std::uint64_t generation, std::uint32_t contract_id,
                           std::span<const std::uint8_t> payload) const noexcept
{
    if (!valid() || generation == 0 || (!payload.empty() && payload.data() == nullptr))
    {
        return error::invalid_argument;
    }
    return send_callback(context, generation, contract_id, payload);
}

message_sender as_sender(channel& output) noexcept
{
    return {&output, channel_generation, channel_send};
}
} // namespace aether::core

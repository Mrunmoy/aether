// SPDX-License-Identifier: MIT
#pragma once

#include "aether/core/sender.hpp"
#include "aether/transports/shared_memory.hpp"

namespace aether::transports
{
/// Borrow an attached shared channel as a core sender. No staging queue or
/// executor is created. The view and its mapping must outlive the returned sender.
[[nodiscard]] inline core::message_sender as_sender(shared_channel& output) noexcept
{
    return {&output, [](void* context) noexcept
            { return static_cast<shared_channel*>(context)->generation(); },
            [](void* context, std::uint64_t generation, std::uint32_t contract_id,
               std::span<const std::uint8_t> payload) noexcept
            {
                auto& channel = *static_cast<shared_channel*>(context);
                if (generation != channel.generation())
                {
                    return core::error::stale_generation;
                }
                switch (channel.send(contract_id, payload))
                {
                    case shared_status::ok: return core::error::ok;
                    case shared_status::full: return core::error::full;
                    case shared_status::closed: return core::error::closed;
                    case shared_status::invalid_argument: return core::error::invalid_argument;
                    case shared_status::insufficient_capacity:
                        return core::error::insufficient_capacity;
                    default: return core::error::transport_failure;
                }
            }};
}
} // namespace aether::transports

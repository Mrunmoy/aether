// SPDX-License-Identifier: MIT
#pragma once
#include "aether/core/pubsub.hpp"
#include "aether/transports/shared_sender.hpp"

namespace aether::transports
{
/** Bind the actual descriptor queue; no local staging queue is created.
 * Publisher operations own the producer role. Its receive/unsubscribe operations
 * may acquire the consumer role only after the platform quiesces the remote
 * consumer. A remote consumer normally reads its own attached view and calls
 * decode_publication, then acknowledges completed access to the ledger owner.
 */
[[nodiscard]] inline core::publication_queue as_publication_queue(shared_channel& queue) noexcept
{
    return {as_sender(queue), &queue,
            [](void* context) noexcept
            {
                auto& value = *static_cast<shared_channel*>(context);
                const auto result = value.pending();
                return core::publication_queue_state{result.status == shared_status::ok
                                                         ? core::error::ok
                                                         : core::error::transport_failure,
                                                     result.count, value.capacity()};
            },
            [](void* context, std::uint64_t generation, std::span<std::uint8_t> bytes) noexcept
            {
                auto& value = *static_cast<shared_channel*>(context);
                if (value.generation() != generation)
                {
                    return core::receive_result{core::error::stale_generation};
                }
                const auto result = value.receive(bytes);
                core::error status;
                switch (result.status)
                {
                    case shared_status::ok: status = core::error::ok; break;
                    case shared_status::empty: status = core::error::empty; break;
                    case shared_status::closed: status = core::error::closed; break;
                    case shared_status::insufficient_capacity:
                        status = core::error::insufficient_capacity;
                        break;
                    default: status = core::error::transport_failure; break;
                }
                return core::receive_result{status, result.contract_id, result.size};
            }};
}
} // namespace aether::transports

// SPDX-License-Identifier: MIT
#pragma once

#include "aether/core/channel.hpp"

namespace aether::core
{
/** Non-owning complete-message publication interface.
 * Callback context must outlive every copy of this interface. A null context
 * is permitted for stateless callbacks; both function pointers are required.
 * Callbacks are synchronous, must not throw or reenter their invoking RPC
 * tracker, and must not retain payload references after returning. An adapter
 * must copy or finish using payload bytes before successful return. Success
 * means accepted, not necessarily delivered. Errors mean neither acceptance
 * nor partial publication. The adapter must validate generation at publication.
 * Caller/platform serialization covers context access and generation changes.
 */
struct message_sender
{
    void* context{};
    std::uint64_t (*generation_callback)(void* context) noexcept {};
    error (*send_callback)(void* context, std::uint64_t generation, std::uint32_t contract_id,
                           std::span<const std::uint8_t> payload) noexcept {};

    /// True only when both callbacks are present; does not inspect context lifetime.
    [[nodiscard]] bool valid() const noexcept;
    /// Current nonzero session identity, or zero for an invalid/unavailable sender.
    [[nodiscard]] std::uint64_t generation() const noexcept;
    /// Validate callbacks, nonzero generation, and payload pointer before dispatch.
    [[nodiscard]] error send(std::uint64_t generation, std::uint32_t contract_id,
                             std::span<const std::uint8_t> payload) const noexcept;
};

/// Borrow a channel as a sender without adding a queue or owning the channel.
[[nodiscard]] message_sender as_sender(channel& output) noexcept;
} // namespace aether::core

// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace aether::core
{
/// Operation outcomes. Rejected operations do not consume queued messages.
enum class error
{
    ok,
    invalid_argument,
    full,
    empty,
    closed,
    stale_generation,
    insufficient_capacity,
    busy,
    generation_exhausted,
    transport_failure
};

inline constexpr std::size_t k_inline_capacity = 64;

/// Caller-owned storage. Do not inspect or modify slots while a channel uses them.
struct message_slot
{
    std::uint32_t contract_id{};
    std::size_t size{};
    std::uint8_t payload[k_inline_capacity]{};
};

/// Receive metadata. Values are meaningful only when status is ok.
struct receive_result
{
    error status;
    std::uint32_t contract_id{};
    std::size_t size{};
};

/** Bounded, unidirectional inline-message channel for serialized caller access.
 * Storage must outlive the channel and be exclusive to it. All operations,
 * including queries and destruction, require external serialization. There
 * are no locks, atomics, callbacks, allocation, or implicit executor calls.
 * Successful send copies the payload; source memory may immediately be reused.
 * Successful receive transfers the queued bytes to caller storage.
 */
class channel
{
public:
    /// Empty or null storage creates an unusable channel; operations reject it.
    explicit channel(std::span<message_slot> storage) noexcept;
    channel(const channel&) = delete;
    channel& operator=(const channel&) = delete;
    channel(channel&&) = delete;
    channel& operator=(channel&&) = delete;

    /// Generation changes on reopen; stale identities never access a new session.
    [[nodiscard]] std::uint64_t generation() const noexcept;
    [[nodiscard]] std::size_t pending() const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;

    /// Copy at most k_inline_capacity bytes. Empty payloads are valid.
    [[nodiscard]] error send(std::uint64_t generation, std::uint32_t contract_id,
                             std::span<const std::uint8_t> payload) noexcept;
    /// Insufficient output storage leaves the message queued and output untouched.
    [[nodiscard]] receive_result receive(std::uint64_t generation,
                                         std::span<std::uint8_t> output) noexcept;
    /// Reject new sends; already accepted messages remain available to receive.
    [[nodiscard]] error close(std::uint64_t generation) noexcept;
    /// Reopen only after close and drain; exhausted generations never wrap.
    [[nodiscard]] error reopen() noexcept;

private:
    [[nodiscard]] error validate(std::uint64_t generation) const noexcept;
    [[nodiscard]] std::size_t next(std::size_t index) const noexcept;

    std::span<message_slot> m_storage;
    std::size_t m_read{};
    std::size_t m_write{};
    std::size_t m_count{};
    std::uint64_t m_generation{1};
    bool m_closed{};
};
} // namespace aether::core

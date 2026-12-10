// SPDX-License-Identifier: MIT
#pragma once

#include "aether/core/sender.hpp"

namespace aether::core
{
inline constexpr std::size_t k_rpc_request_prefix = 16;
inline constexpr std::size_t k_rpc_response_prefix = 20;
inline constexpr std::size_t k_rpc_request_capacity = k_inline_capacity - k_rpc_request_prefix;
inline constexpr std::size_t k_rpc_response_capacity = k_inline_capacity - k_rpc_response_prefix;

/// Correlation identity scoped to one outgoing sender session.
struct request_key
{
    std::uint64_t generation{};
    std::uint64_t id{};
};

enum class rpc_status
{
    ok,
    invalid_argument,
    full,
    stopped,
    stale_generation,
    identity_exhausted,
    transport_rejected,
    unknown_request,
    pending,
    insufficient_capacity,
    contract_mismatch,
    duplicate_response,
    late_response,
    clock_regressed
};

/// Accepted requests retain one terminal outcome until take() collects it.
enum class rpc_state
{
    vacant,
    pending,
    responded,
    cancelled,
    timed_out,
    shutdown,
    transport_failure
};

/// Absolute deadline in caller-defined monotonic ticks; no wrap is supported.
struct rpc_deadline
{
    bool enabled{};
    std::uint64_t tick{};
};

/// Caller-owned pending/completion storage, exclusive to one tracker.
class pending_request
{
public:
    pending_request() = default;
    pending_request(const pending_request&) = delete;
    pending_request& operator=(const pending_request&) = delete;

private:
    friend class rpc_tracker;
    request_key m_key{};
    rpc_state m_state{rpc_state::vacant};
    std::uint32_t m_contract_id{};
    rpc_deadline m_deadline{};
    std::uint32_t m_remote_status{};
    std::size_t m_size{};
    std::uint8_t m_payload[k_rpc_response_capacity]{};
};

struct submission_result
{
    rpc_status status;
    request_key key{};
    error transport_status{error::ok};
};

/// Metadata is valid only when status is ok; poll does not consume completion.
struct completion_result
{
    rpc_status status;
    rpc_state state{rpc_state::vacant};
    std::uint32_t remote_status{};
    std::size_t size{};
};

/// Decoded payload borrows the input frame and must not outlive it.
struct request_view
{
    rpc_status status;
    request_key key{};
    std::span<const std::uint8_t> payload{};
};

/// Decode the explicit little-endian request prefix used by this messaging adapter.
[[nodiscard]] request_view decode_request(std::span<const std::uint8_t> frame) noexcept;

/// Send a correlated response through an injected complete-message sender.
[[nodiscard]] error send_response(message_sender output, std::uint64_t output_generation,
                                  std::uint32_t contract_id, request_key request,
                                  std::uint32_t remote_status,
                                  std::span<const std::uint8_t> payload) noexcept;
/// Convenience overload borrowing an existing channel through as_sender().
[[nodiscard]] error send_response(channel& output, std::uint64_t output_generation,
                                  std::uint32_t contract_id, request_key request,
                                  std::uint32_t remote_status,
                                  std::span<const std::uint8_t> payload) noexcept;

/** Bounded async RPC tracker driven directly by its caller.
 * All access is externally serialized. There are no completion callbacks,
 * waits, clock queries, threads, or allocations. The outgoing sender context,
 * entries, and their storage must outlive the tracker. Sender callbacks must
 * not reenter this tracker. One tracker owns the correlation namespace of a
 * sender session. Each operation examines at most the configured entries.
 */
class rpc_tracker
{
public:
    /** Bind one outgoing sender generation. first_request_id permits restored
     * counters; caller must ensure no identity reuse in this sender session.
     * Zero is invalid. Exhaustion stops submission rather than wrapping.
     */
    rpc_tracker(message_sender outgoing, std::span<pending_request> entries,
                std::uint64_t first_request_id = 1) noexcept;
    /// Convenience overload borrowing a channel; no additional queue is constructed.
    rpc_tracker(channel& outgoing, std::span<pending_request> entries,
                std::uint64_t first_request_id = 1) noexcept;
    rpc_tracker(const rpc_tracker&) = delete;
    rpc_tracker& operator=(const rpc_tracker&) = delete;
    rpc_tracker(rpc_tracker&&) = delete;
    rpc_tracker& operator=(rpc_tracker&&) = delete;

    /// Successful sender publication accepts the request and reserves completion storage.
    [[nodiscard]] submission_result submit(std::uint32_t contract_id,
                                           std::span<const std::uint8_t> payload,
                                           rpc_deadline deadline = {}) noexcept;
    /// Process one complete response payload received through caller-driven dispatch.
    [[nodiscard]] rpc_status accept_response(std::uint32_t contract_id,
                                             std::span<const std::uint8_t> frame) noexcept;
    /// Accept already decoded transport metadata, without rebuilding a local RPC prefix.
    [[nodiscard]] rpc_status accept_response(request_key key, std::uint32_t contract_id,
                                             std::uint32_t remote_status,
                                             std::span<const std::uint8_t> payload) noexcept;
    /// Return pending or terminal metadata without releasing the entry.
    [[nodiscard]] completion_result poll(request_key key) const noexcept;
    /// Copy and collect a terminal result; insufficient output retains completion.
    [[nodiscard]] completion_result take(request_key key, std::span<std::uint8_t> output) noexcept;
    /// Local cancellation only; does not retract or cancel execution at the peer.
    [[nodiscard]] rpc_status cancel(request_key key) noexcept;
    /// Complete expired pending requests. Backward ticks reject without mutation.
    [[nodiscard]] rpc_status expire(std::uint64_t now) noexcept;
    /// Stop submissions and complete pending requests, preserving earlier terminal results.
    void shutdown() noexcept;
    /// Report transport failure and stop submissions; terminal results remain collectable.
    void transport_failed() noexcept;

private:
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] pending_request* find(request_key key) noexcept;
    [[nodiscard]] const pending_request* find(request_key key) const noexcept;
    [[nodiscard]] rpc_status check_key(request_key key) const noexcept;
    void stop(rpc_state reason) noexcept;

    message_sender m_outgoing;
    std::span<pending_request> m_entries;
    std::uint64_t m_generation;
    std::uint64_t m_next_id;
    std::uint64_t m_last_tick{};
    bool m_has_tick{};
    bool m_stopped{};
    bool m_exhausted{};
};
} // namespace aether::core

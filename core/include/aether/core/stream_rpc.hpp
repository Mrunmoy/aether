// SPDX-License-Identifier: MIT
#pragma once

#include "aether/core/rpc.hpp"
#include "aether/core/stream.hpp"

namespace aether::core
{
inline constexpr std::uint32_t k_stream_rpc_max_payload = 48;
inline constexpr std::size_t k_stream_rpc_buffer_size = k_wire_overhead + k_stream_rpc_max_payload;

enum class stream_rpc_status
{
    ok,
    invalid_argument,
    stopped,
    decoder_failure
};

/// Per-call accounting. Every valid envelope has exactly one disposition below.
struct stream_rpc_counts
{
    std::size_t completed{};
    std::size_t wrong_kind{};
    std::size_t stale_generation{};
    std::size_t malformed_response{};
    std::size_t late_response{};
    std::size_t duplicate_response{};
    std::size_t unknown_request{};
    std::size_t contract_mismatch{};
    std::size_t other_rpc_rejection{};
    std::size_t parser_rejections{};
};

struct stream_rpc_feed_result
{
    stream_rpc_status status;
    std::size_t consumed{};
    std::size_t frames{};
    stream_rpc_counts counts{};
    rpc_status last_rpc_status{rpc_status::ok};
};

/** Client-side bridge from core RPC to the portable wire envelope.
 * TX/RX storage must be disjoint, exclusive and outlive the bridge; each must
 * hold k_wire_overhead + max_payload bytes. max_payload is in [4,48]. All access
 * is caller-serialized. One tracker owns this sender session. No channel queue,
 * driver, allocation, callback completion, clock, or background execution exists.
 */
class stream_rpc_bridge
{
public:
    stream_rpc_bridge(std::uint64_t generation, std::span<std::uint8_t> tx_storage,
                      std::span<std::uint8_t> rx_storage,
                      std::uint32_t max_payload = k_stream_rpc_max_payload) noexcept;
    stream_rpc_bridge(const stream_rpc_bridge&) = delete;
    stream_rpc_bridge& operator=(const stream_rpc_bridge&) = delete;
    stream_rpc_bridge(stream_rpc_bridge&&) = delete;
    stream_rpc_bridge& operator=(stream_rpc_bridge&&) = delete;

    /// Borrow this session for rpc_tracker; the bridge must outlive the tracker.
    [[nodiscard]] message_sender sender() noexcept;
    /// Zero denotes an invalid or aborted bridge.
    [[nodiscard]] std::uint64_t generation() const noexcept;
    /// Borrow remaining TX bytes until consume, another send, abort, or destruction.
    [[nodiscard]] std::span<const std::uint8_t> tx_view() const noexcept;
    /// Commit bytes actually written; excess count rejects without mutation.
    [[nodiscard]] error tx_consume(std::size_t bytes) noexcept;
    /// Consume bounded input and envelopes. Re-feed input.subspan(result.consumed).
    /// Response payloads are copied into tracker entries before RX views are retired.
    [[nodiscard]] stream_rpc_feed_result feed(rpc_tracker& tracker,
                                             std::span<const std::uint8_t> input,
                                             std::size_t byte_budget,
                                             std::size_t frame_budget) noexcept;
    /// Permanently stop this session, fail pending RPC, and discard TX/RX bytes.
    /// Caller must stop I/O/device access to borrowed storage before invoking.
    [[nodiscard]] stream_rpc_status abort(rpc_tracker& tracker) noexcept;

private:
    [[nodiscard]] error send_request(std::uint64_t generation, std::uint32_t contract_id,
                                     std::span<const std::uint8_t> local_frame) noexcept;
    void dispatch(rpc_tracker& tracker, const wire_decode_result& frame,
                  stream_rpc_feed_result& result) noexcept;

    std::span<std::uint8_t> m_tx;
    stream_decoder m_decoder;
    std::uint64_t m_generation;
    std::uint32_t m_max_payload;
    std::size_t m_tx_size{};
    std::size_t m_tx_consumed{};
    bool m_valid{};
    bool m_aborted{};
};
} // namespace aether::core

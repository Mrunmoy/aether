// SPDX-License-Identifier: MIT
#pragma once
#include "aether/core/wire.hpp"

namespace aether::core
{
enum class stream_status
{
    progress,
    frame_ready,
    invalid_argument,
    no_frame
};

struct stream_result
{
    stream_status status;
    std::size_t consumed{};
    std::size_t rejected{};
    wire_decode_result frame{wire_status::incomplete};
};

/** Caller-driven incremental envelope parser. Exclusive caller storage must
 * outlive the parser and hold k_wire_overhead + max_payload bytes. All calls
 * require serialization. Input spans must not alias storage. No allocation,
 * driver, clock, notification, thread or implicit deadline handling.
 */
class stream_decoder
{
public:
    stream_decoder(std::span<std::uint8_t> storage, std::uint32_t max_payload) noexcept;
    stream_decoder(const stream_decoder&) = delete;
    stream_decoder& operator=(const stream_decoder&) = delete;
    stream_decoder(stream_decoder&&) = delete;
    stream_decoder& operator=(stream_decoder&&) = delete;

    /// Accept at most byte_budget input bytes. Stops at a valid envelope, which
    /// remains stable until consume/reset; subsequent feed accepts no bytes.
    /// Existing buffered suffixes can yield a frame even with a zero byte budget.
    /// Local work is O((capacity + accepted input bytes) * capacity); see STREAM.md.
    [[nodiscard]] stream_result feed(std::span<const std::uint8_t> input,
                                     std::size_t byte_budget) noexcept;
    /// Retire the ready envelope while preserving any buffered trailing suffix.
    [[nodiscard]] stream_status consume() noexcept;
    /// Explicit timeout/interruption recovery: discard all buffered bytes and views.
    [[nodiscard]] stream_status reset() noexcept;
    [[nodiscard]] std::size_t buffered() const noexcept;

private:
    void discard_prefix(std::size_t count) noexcept;
    void resynchronize(std::size_t start) noexcept;
    [[nodiscard]] bool prefix_matches(std::size_t offset) const noexcept;
    std::span<std::uint8_t> m_storage;
    std::uint32_t m_max_payload{};
    std::size_t m_size{};
    bool m_valid{};
    wire_decode_result m_ready{wire_status::incomplete};
};
} // namespace aether::core

// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace aether::transports
{
inline constexpr std::size_t k_shared_alignment = 64;
inline constexpr std::size_t k_shared_payload_capacity = 64;

enum class shared_status
{
    ok,
    invalid_argument,
    invalid_layout,
    stale_generation,
    full,
    empty,
    closed,
    insufficient_capacity
};

struct shared_size_result
{
    shared_status status;
    std::size_t bytes{};
};
struct shared_receive_result
{
    shared_status status;
    std::uint32_t contract_id{};
    std::size_t size{};
};

struct shared_pending_result
{
    shared_status status;
    std::uint32_t count{};
};

/// Capacity must be a power of two in [1, 2^30]. Includes metadata and slot storage.
[[nodiscard]] shared_size_result shared_region_size(std::uint32_t capacity) noexcept;

/// Construct a new region in aligned, writable caller storage. Requires exclusive
/// access: no attached users, in-flight accesses or devices may touch the region.
/// Generation must be nonzero and never reused for this platform resource identity.
[[nodiscard]] shared_status initialize_shared_region(std::span<std::byte> region,
                                                     std::uint32_t capacity,
                                                     std::uint64_t generation) noexcept;

/** Process-local view over a pointer-free SPSC region. Exactly one producer owns
 * send/shutdown and exactly one consumer owns receive; each role serializes its
 * own calls. Region memory and immutable metadata must stay stable while attached.
 * This ABI is qualified only for Linux shared mappings with lock-free uint32
 * atomics; ISO C++ alone does not guarantee interprocess atomic operation.
 */
class shared_channel
{
public:
    shared_channel() = default;
    shared_channel(const shared_channel&) = delete;
    shared_channel& operator=(const shared_channel&) = delete;
    shared_channel(shared_channel&&) = delete;
    shared_channel& operator=(shared_channel&&) = delete;

    /// Validate layout and generation once, freezing bounds into this local view.
    /// Must not replace a view while any operation on that view is active.
    [[nodiscard]] shared_status attach(std::span<std::byte> region,
                                       std::uint64_t expected_generation) noexcept;
    /// Producer only. Input must be disjoint from the shared region.
    [[nodiscard]] shared_status send(std::uint32_t contract_id,
                                     std::span<const std::uint8_t> payload) noexcept;
    /// Consumer only. Output must be disjoint from the shared region.
    [[nodiscard]] shared_receive_result receive(std::span<std::uint8_t> output) noexcept;
    /// Producer only, serialized after its final send. Existing messages may drain.
    [[nodiscard]] shared_status shutdown() noexcept;
    /// Producer-side bounded snapshot. Serialize with sends; consumer may progress.
    [[nodiscard]] shared_pending_result pending() const noexcept;
    [[nodiscard]] std::uint32_t capacity() const noexcept;
    [[nodiscard]] std::uint64_t generation() const noexcept;

private:
    std::byte* m_region{};
    std::uint32_t m_capacity{};
    std::uint64_t m_generation{};
};
} // namespace aether::transports

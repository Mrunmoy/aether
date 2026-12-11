// SPDX-License-Identifier: MIT
#include "aether/transports/shared_memory.hpp"

#include <atomic>
#include <limits>
#include <new>

namespace aether::transports
{
namespace
{
constexpr std::uint32_t k_magic = 0x4153484dU;
constexpr std::uint32_t k_version = 1;
constexpr std::uint32_t k_max_capacity = 1U << 30;
static_assert(std::atomic<std::uint32_t>::is_always_lock_free,
              "Shared transport requires lock-free uint32 atomics");

struct alignas(k_shared_alignment) region_header
{
    std::uint32_t magic{};
    std::uint32_t version{};
    std::uint32_t header_bytes{};
    std::uint32_t slot_bytes{};
    std::uint32_t capacity{};
    std::uint64_t generation{};
    std::uint64_t region_bytes{};
    alignas(k_shared_alignment) std::atomic<std::uint32_t> head{0};
    alignas(k_shared_alignment) std::atomic<std::uint32_t> tail{0};
    alignas(k_shared_alignment) std::atomic<std::uint32_t> closed{0};
};
struct message_slot
{
    std::uint32_t contract_id{};
    std::uint32_t size{};
    std::uint8_t payload[k_shared_payload_capacity]{};
};

bool aligned(std::span<std::byte> region) noexcept
{
    return region.data() != nullptr &&
           reinterpret_cast<std::uintptr_t>(region.data()) % k_shared_alignment == 0;
}
region_header& header(std::byte* region) noexcept
{
    return *reinterpret_cast<region_header*>(region);
}
message_slot& slot(std::byte* region, std::uint32_t index) noexcept
{
    return *reinterpret_cast<message_slot*>(region + sizeof(region_header) +
                                            static_cast<std::size_t>(index) * sizeof(message_slot));
}
} // namespace

shared_size_result shared_region_size(std::uint32_t capacity) noexcept
{
    if (capacity == 0 || capacity > k_max_capacity || (capacity & (capacity - 1)) != 0)
    {
        return {shared_status::invalid_argument};
    }
    if (static_cast<std::uint64_t>(capacity) >
        (std::numeric_limits<std::size_t>::max() - sizeof(region_header)) / sizeof(message_slot))
    {
        return {shared_status::invalid_argument};
    }
    return {shared_status::ok,
            sizeof(region_header) + static_cast<std::size_t>(capacity) * sizeof(message_slot)};
}

shared_status initialize_shared_region(std::span<std::byte> region, std::uint32_t capacity,
                                       std::uint64_t generation) noexcept
{
    const auto required = shared_region_size(capacity);
    if (required.status != shared_status::ok || !aligned(region) || generation == 0)
    {
        return shared_status::invalid_argument;
    }
    if (region.size() < required.bytes)
    {
        return shared_status::insufficient_capacity;
    }
    auto* initialized = ::new (static_cast<void*>(region.data())) region_header{};
    initialized->version = k_version;
    initialized->header_bytes = sizeof(region_header);
    initialized->slot_bytes = sizeof(message_slot);
    initialized->capacity = capacity;
    initialized->generation = generation;
    initialized->region_bytes = required.bytes;
    for (std::uint32_t index = 0; index < capacity; ++index)
    {
        auto* location = region.data() + sizeof(region_header) +
                         static_cast<std::size_t>(index) * sizeof(message_slot);
        ::new (static_cast<void*>(location)) message_slot{};
    }
    // Publication to another process is coordinated externally, after return.
    initialized->magic = k_magic;
    return shared_status::ok;
}

shared_status shared_channel::attach(std::span<std::byte> region,
                                     std::uint64_t expected_generation) noexcept
{
    if (!aligned(region) || expected_generation == 0)
    {
        return shared_status::invalid_argument;
    }
    if (region.size() < sizeof(region_header))
    {
        return shared_status::insufficient_capacity;
    }
    const auto& shared = header(region.data());
    if (shared.magic != k_magic || shared.version != k_version ||
        shared.header_bytes != sizeof(region_header) || shared.slot_bytes != sizeof(message_slot))
    {
        return shared_status::invalid_layout;
    }
    const auto required = shared_region_size(shared.capacity);
    if (required.status != shared_status::ok || shared.region_bytes != required.bytes)
    {
        return shared_status::invalid_layout;
    }
    if (region.size() < required.bytes)
    {
        return shared_status::insufficient_capacity;
    }
    if (shared.generation != expected_generation)
    {
        return shared_status::stale_generation;
    }
    m_region = region.data();
    m_capacity = shared.capacity;
    m_generation = shared.generation;
    return shared_status::ok;
}

shared_status shared_channel::send(std::uint32_t contract_id,
                                   std::span<const std::uint8_t> payload) noexcept
{
    if (m_region == nullptr || payload.size() > k_shared_payload_capacity ||
        (!payload.empty() && payload.data() == nullptr))
    {
        return shared_status::invalid_argument;
    }
    auto& shared = header(m_region);
    const auto closed = shared.closed.load(std::memory_order_acquire);
    if (closed > 1)
    {
        return shared_status::invalid_layout;
    }
    if (closed != 0)
    {
        return shared_status::closed;
    }
    const auto head = shared.head.load(std::memory_order_relaxed);
    const auto tail = shared.tail.load(std::memory_order_acquire);
    const auto used = static_cast<std::uint32_t>(head - tail);
    if (used > m_capacity)
    {
        return shared_status::invalid_layout;
    }
    if (used == m_capacity)
    {
        return shared_status::full;
    }
    auto& message = slot(m_region, head & (m_capacity - 1));
    message.contract_id = contract_id;
    message.size = static_cast<std::uint32_t>(payload.size());
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        message.payload[i] = payload[i];
    }
    shared.head.store(head + 1, std::memory_order_release);
    return shared_status::ok;
}

shared_receive_result shared_channel::receive(std::span<std::uint8_t> output) noexcept
{
    if (m_region == nullptr || (!output.empty() && output.data() == nullptr))
    {
        return {shared_status::invalid_argument};
    }
    auto& shared = header(m_region);
    const auto tail = shared.tail.load(std::memory_order_relaxed);
    auto head = shared.head.load(std::memory_order_acquire);
    if (head == tail)
    {
        const auto closed = shared.closed.load(std::memory_order_acquire);
        if (closed > 1)
        {
            return {shared_status::invalid_layout};
        }
        if (closed == 0)
        {
            return {shared_status::empty};
        }
        // Acquire shutdown before reloading head, so the final published message
        // cannot be mistaken for a closed-and-drained channel.
        head = shared.head.load(std::memory_order_acquire);
        if (head == tail)
        {
            return {shared_status::closed};
        }
    }
    if (static_cast<std::uint32_t>(head - tail) > m_capacity)
    {
        return {shared_status::invalid_layout};
    }
    const auto& message = slot(m_region, tail & (m_capacity - 1));
    const auto size = message.size;
    const auto contract_id = message.contract_id;
    if (size > k_shared_payload_capacity)
    {
        return {shared_status::invalid_layout};
    }
    if (output.size() < size)
    {
        return {shared_status::insufficient_capacity};
    }
    for (std::size_t i = 0; i < size; ++i)
    {
        output[i] = message.payload[i];
    }
    shared.tail.store(tail + 1, std::memory_order_release);
    return {shared_status::ok, contract_id, size};
}

shared_status shared_channel::shutdown() noexcept
{
    if (m_region == nullptr)
    {
        return shared_status::invalid_argument;
    }
    header(m_region).closed.store(1, std::memory_order_release);
    return shared_status::ok;
}
std::uint32_t shared_channel::capacity() const noexcept
{
    return m_capacity;
}
shared_pending_result shared_channel::pending() const noexcept
{
    if (m_region == nullptr)
    {
        return {shared_status::invalid_argument};
    }
    const auto& shared = header(m_region);
    const auto head = shared.head.load(std::memory_order_relaxed);
    const auto tail = shared.tail.load(std::memory_order_acquire);
    const auto count = static_cast<std::uint32_t>(head - tail);
    return count <= m_capacity ? shared_pending_result{shared_status::ok, count}
                               : shared_pending_result{shared_status::invalid_layout};
}
std::uint64_t shared_channel::generation() const noexcept
{
    return m_generation;
}
} // namespace aether::transports

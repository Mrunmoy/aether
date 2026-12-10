// SPDX-License-Identifier: MIT
#include "aether/core/stream.hpp"

#include <limits>

namespace aether::core
{
namespace
{
constexpr std::uint8_t k_magic[] = {'A', 'T', 'H', 'R'};
bool overlaps(std::span<const std::uint8_t> input, std::span<std::uint8_t> output) noexcept
{
    if (input.empty() || output.empty())
    {
        return false;
    }
    const auto source = reinterpret_cast<std::uintptr_t>(input.data());
    const auto destination = reinterpret_cast<std::uintptr_t>(output.data());
    return source >= destination ? source - destination < output.size()
                                 : destination - source < input.size();
}
} // namespace

stream_decoder::stream_decoder(std::span<std::uint8_t> storage, std::uint32_t max_payload) noexcept
    : m_max_payload(max_payload)
{
    const auto length = static_cast<std::uint64_t>(max_payload);
    if (length > std::numeric_limits<std::size_t>::max() - k_wire_overhead ||
        storage.data() == nullptr)
    {
        return;
    }
    const auto required = k_wire_overhead + static_cast<std::size_t>(length);
    if (storage.size() < required)
    {
        return;
    }
    m_storage = storage.first(required);
    m_valid = true;
}

bool stream_decoder::prefix_matches(std::size_t offset) const noexcept
{
    const auto remaining = m_size - offset;
    const auto count = remaining < 4 ? remaining : 4;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (m_storage[offset + i] != k_magic[i])
        {
            return false;
        }
    }
    return true;
}

void stream_decoder::discard_prefix(std::size_t count) noexcept
{
    const auto remaining = m_size - count;
    for (std::size_t i = 0; i < remaining; ++i)
    {
        m_storage[i] = m_storage[count + i];
    }
    m_size = remaining;
}

void stream_decoder::resynchronize(std::size_t start) noexcept
{
    for (std::size_t offset = start; offset < m_size; ++offset)
    {
        if (prefix_matches(offset))
        {
            discard_prefix(offset);
            return;
        }
    }
    m_size = 0;
}

stream_result stream_decoder::feed(std::span<const std::uint8_t> input,
                                   std::size_t byte_budget) noexcept
{
    if (!m_valid || (!input.empty() && input.data() == nullptr) || overlaps(input, m_storage))
    {
        return {stream_status::invalid_argument};
    }
    if (m_ready.status == wire_status::ok)
    {
        return {stream_status::frame_ready, 0, 0, m_ready};
    }
    stream_result result{stream_status::progress};
    const auto limit = input.size() < byte_budget ? input.size() : byte_budget;
    while (true)
    {
        if (m_size != 0 && !prefix_matches(0))
        {
            resynchronize(1);
        }
        if (m_size >= k_wire_header_size)
        {
            const auto decoded = decode_wire(m_storage.first(m_size), m_max_payload);
            if (decoded.status == wire_status::ok)
            {
                m_ready = decoded;
                result.status = stream_status::frame_ready;
                result.frame = decoded;
                return result;
            }
            if (decoded.status != wire_status::incomplete)
            {
                // Each rejection removes at least one byte; suffix scans are bounded.
                if (result.rejected != std::numeric_limits<std::size_t>::max())
                {
                    ++result.rejected;
                }
                resynchronize(1);
                continue;
            }
        }
        if (result.consumed == limit)
        {
            return result;
        }
        // Valid configured lengths always complete by capacity. This fallback
        // also keeps storage bounded if a future codec changes that contract.
        if (m_size == m_storage.size())
        {
            resynchronize(1);
            continue;
        }
        m_storage[m_size] = input[result.consumed];
        ++m_size;
        ++result.consumed;
    }
}

stream_status stream_decoder::consume() noexcept
{
    if (!m_valid)
    {
        return stream_status::invalid_argument;
    }
    if (m_ready.status != wire_status::ok)
    {
        return stream_status::no_frame;
    }
    const auto consumed = m_ready.consumed;
    m_ready = {wire_status::incomplete};
    discard_prefix(consumed);
    return stream_status::progress;
}

stream_status stream_decoder::reset() noexcept
{
    if (!m_valid)
    {
        return stream_status::invalid_argument;
    }
    m_ready = {wire_status::incomplete};
    m_size = 0;
    return stream_status::progress;
}

std::size_t stream_decoder::buffered() const noexcept
{
    return m_size;
}
} // namespace aether::core

// SPDX-License-Identifier: MIT
#include "aether/core/channel.hpp"

#include <limits>

namespace aether::core
{
channel::channel(std::span<message_slot> storage) noexcept
    : m_storage(storage)
{
}

std::uint64_t channel::generation() const noexcept
{
    return m_generation;
}

std::size_t channel::pending() const noexcept
{
    return m_count;
}

std::size_t channel::capacity() const noexcept
{
    return m_storage.size();
}

error channel::validate(std::uint64_t generation) const noexcept
{
    if (m_storage.empty() || m_storage.data() == nullptr)
    {
        return error::invalid_argument;
    }
    return generation == m_generation ? error::ok : error::stale_generation;
}

std::size_t channel::next(std::size_t index) const noexcept
{
    return index == m_storage.size() - 1 ? 0 : index + 1;
}

error channel::send(std::uint64_t generation, std::uint32_t contract_id,
                    std::span<const std::uint8_t> payload) noexcept
{
    const error status = validate(generation);
    if (status != error::ok)
    {
        return status;
    }
    if (payload.size() > k_inline_capacity || (!payload.empty() && payload.data() == nullptr))
    {
        return error::invalid_argument;
    }
    if (m_closed)
    {
        return error::closed;
    }
    if (m_count == m_storage.size())
    {
        return error::full;
    }
    message_slot& slot = m_storage[m_write];
    slot.contract_id = contract_id;
    slot.size = payload.size();
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        slot.payload[i] = payload[i];
    }
    // Publication occurs only after the entire message has been copied.
    m_write = next(m_write);
    ++m_count;
    return error::ok;
}

receive_result channel::receive(std::uint64_t generation, std::span<std::uint8_t> output) noexcept
{
    const error status = validate(generation);
    if (status != error::ok)
    {
        return {status};
    }
    if (!output.empty() && output.data() == nullptr)
    {
        return {error::invalid_argument};
    }
    if (m_count == 0)
    {
        return {m_closed ? error::closed : error::empty};
    }
    const message_slot& slot = m_storage[m_read];
    if (output.size() < slot.size)
    {
        return {error::insufficient_capacity};
    }
    for (std::size_t i = 0; i < slot.size; ++i)
    {
        output[i] = slot.payload[i];
    }
    const receive_result result{error::ok, slot.contract_id, slot.size};
    m_read = next(m_read);
    --m_count;
    return result;
}

error channel::close(std::uint64_t generation) noexcept
{
    const error status = validate(generation);
    if (status != error::ok)
    {
        return status;
    }
    m_closed = true;
    return error::ok;
}

error channel::reopen() noexcept
{
    const error status = validate(m_generation);
    if (status != error::ok)
    {
        return status;
    }
    if (!m_closed || m_count != 0)
    {
        return error::busy;
    }
    if (m_generation == std::numeric_limits<std::uint64_t>::max())
    {
        return error::generation_exhausted;
    }
    ++m_generation;
    m_closed = false;
    return error::ok;
}
} // namespace aether::core

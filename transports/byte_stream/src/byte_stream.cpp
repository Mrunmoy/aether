// SPDX-License-Identifier: MIT
#include "aether/transports/byte_stream.hpp"

#include <algorithm>
namespace aether::transports
{
byte_endpoint rpc_byte_endpoint::endpoint() noexcept
{
    return {this,
            [](void* c) noexcept { return static_cast<rpc_byte_endpoint*>(c)->bridge.tx_view(); },
            [](void* c, std::size_t n) noexcept
            { return static_cast<rpc_byte_endpoint*>(c)->bridge.tx_consume(n) == core::error::ok; },
            [](void* c, std::span<const std::uint8_t> bytes, std::size_t frames) noexcept
            {
                auto& self = *static_cast<rpc_byte_endpoint*>(c);
                const auto result = self.bridge.feed(self.tracker, bytes, bytes.size(), frames);
                return byte_feed_result{result.status == core::stream_rpc_status::ok
                                            ? byte_endpoint_status::ok
                                        : result.status == core::stream_rpc_status::backpressure
                                            ? byte_endpoint_status::backpressure
                                            : byte_endpoint_status::failure,
                                        result.consumed, result.frames};
            },
            [](void* c) noexcept
            {
                return static_cast<rpc_byte_endpoint*>(c)->bridge.reset_rx() ==
                       core::stream_rpc_status::ok;
            }};
}
byte_stream_pump::byte_stream_pump(byte_io io, byte_endpoint endpoint,
                                   std::span<std::uint8_t> scratch) noexcept
    : m_io(io)
    , m_endpoint(endpoint)
    , m_scratch(scratch)
{
    m_valid = io.read && io.write && endpoint.tx_view && endpoint.tx_consume && endpoint.feed &&
              endpoint.reset_rx && scratch.data() && !scratch.empty();
}
std::size_t byte_stream_pump::buffered() const noexcept
{
    return m_end - m_begin;
}
bool byte_stream_pump::reset_rx() noexcept
{
    if (!m_valid || !m_endpoint.reset_rx(m_endpoint.context))
    {
        return false;
    }
    m_begin = m_end = 0;
    return true;
}
byte_pump_result byte_stream_pump::progress(byte_pump_budget budget) noexcept
{
    byte_pump_result result;
    if (!m_valid)
    {
        result.status = byte_pump_status::invalid_argument;
        return result;
    }
    const auto classify = [&result](byte_io_result io, std::size_t offered) noexcept
    {
        if (io.bytes > offered || (io.status != byte_io_status::ok && io.bytes != 0) ||
            (io.status == byte_io_status::ok && io.bytes == 0))
        {
            result.status = byte_pump_status::io_failure;
            return false;
        }
        switch (io.status)
        {
            case byte_io_status::ok: return true;
            case byte_io_status::would_block: ++result.would_block; return true;
            case byte_io_status::interrupted: ++result.interruptions; return true;
            case byte_io_status::closed: result.status = byte_pump_status::closed; return false;
            case byte_io_status::failure:
                result.status = byte_pump_status::io_failure;
                return false;
        }
        result.status = byte_pump_status::io_failure;
        return false;
    };
    auto tx = m_endpoint.tx_view(m_endpoint.context);
    if (!tx.empty() && budget.write_bytes && budget.io_calls)
    {
        tx = tx.first(std::min(tx.size(), budget.write_bytes));
        const auto io = m_io.write(m_io.context, tx);
        ++result.io_calls;
        if (!classify(io, tx.size()))
        {
            return result;
        }
        if (io.bytes)
        {
            result.written += io.bytes;
            if (!m_endpoint.tx_consume(m_endpoint.context, io.bytes))
            {
                result.status = byte_pump_status::endpoint_failure;
                return result;
            }
        }
    }
    const auto feed = [&]() noexcept
    {
        if (result.frames == budget.frames)
        {
            return false;
        }
        const auto bytes = m_scratch.subspan(m_begin, buffered());
        const auto fed = m_endpoint.feed(m_endpoint.context, bytes, budget.frames - result.frames);
        if (fed.consumed > bytes.size() || fed.frames > budget.frames - result.frames)
        {
            result.status = byte_pump_status::endpoint_failure;
            return false;
        }
        m_begin += fed.consumed;
        result.consumed += fed.consumed;
        result.frames += fed.frames;
        if (m_begin == m_end)
        {
            m_begin = m_end = 0;
        }
        if (fed.status != byte_endpoint_status::ok)
        {
            result.status = fed.status == byte_endpoint_status::backpressure
                                ? byte_pump_status::backpressure
                                : byte_pump_status::endpoint_failure;
            return false;
        }
        return buffered() == 0 && result.frames < budget.frames;
    };
    // Retry a retained ready notification even when no new bytes are available.
    if (!feed())
    {
        return result;
    }
    if (budget.read_bytes && result.io_calls < budget.io_calls)
    {
        const auto offered = m_scratch.first(std::min(m_scratch.size(), budget.read_bytes));
        const auto io = m_io.read(m_io.context, offered);
        ++result.io_calls;
        if (!classify(io, offered.size()))
        {
            return result;
        }
        result.read = io.bytes;
        m_end = io.bytes;
        if (io.bytes)
        {
            (void)feed();
        }
    }
    return result;
}
} // namespace aether::transports

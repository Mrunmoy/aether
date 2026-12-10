// SPDX-License-Identifier: MIT
#include "aether/core/stream_rpc.hpp"

namespace aether::core
{
namespace
{
bool overlaps(std::span<std::uint8_t> first, std::span<std::uint8_t> second) noexcept
{
    const auto first_address = reinterpret_cast<std::uintptr_t>(first.data());
    const auto second_address = reinterpret_cast<std::uintptr_t>(second.data());
    return first_address <= second_address ? second_address - first_address < first.size()
                                           : first_address - second_address < second.size();
}
} // namespace

stream_rpc_bridge::stream_rpc_bridge(std::uint64_t generation, std::span<std::uint8_t> tx_storage,
                                     std::span<std::uint8_t> rx_storage, std::uint32_t max_payload,
                                     stream_notification_handler notifications) noexcept
    : m_notifications(notifications), m_tx(tx_storage), m_decoder(rx_storage, max_payload),
      m_generation(generation), m_max_payload(max_payload)
{
    m_valid = generation != 0 && max_payload >= 4 && max_payload <= k_stream_rpc_payload_limit &&
              tx_storage.data() != nullptr && rx_storage.data() != nullptr &&
              tx_storage.size() >= k_wire_overhead + max_payload &&
              rx_storage.size() >= k_wire_overhead + max_payload &&
              !overlaps(tx_storage, rx_storage);
    if (m_valid)
    {
        m_valid = m_decoder.reset() == stream_status::progress;
    }
}

message_sender stream_rpc_bridge::sender() noexcept
{
    return {this, [](void *context) noexcept
            { return static_cast<stream_rpc_bridge *>(context)->generation(); },
            [](void *context, std::uint64_t generation, std::uint32_t contract_id,
               std::span<const std::uint8_t> frame) noexcept
            {
                return static_cast<stream_rpc_bridge *>(context)->send_request(generation,
                                                                               contract_id, frame);
            }};
}

message_sender stream_rpc_bridge::notification_sender() noexcept
{
    return {this, [](void *context) noexcept
            { return static_cast<stream_rpc_bridge *>(context)->generation(); },
            [](void *context, std::uint64_t generation, std::uint32_t contract,
               std::span<const std::uint8_t> payload) noexcept
            {
                return static_cast<stream_rpc_bridge *>(context)->send_notification(
                    generation, contract, payload);
            }};
}
error stream_rpc_bridge::send_notification(std::uint64_t generation, std::uint32_t contract,
                                           std::span<const std::uint8_t> payload) noexcept
{
    if (!m_valid || contract == 0)
    {
        return error::invalid_argument;
    }
    if (m_aborted)
    {
        return error::closed;
    }
    if (generation != m_generation)
    {
        return error::stale_generation;
    }
    if (m_tx_size != 0)
    {
        return error::full;
    }
    const auto result = encode_wire({wire_kind::notification, generation, 0, contract}, payload,
                                    m_tx, m_max_payload);
    if (result.status == wire_status::insufficient_capacity)
    {
        return error::insufficient_capacity;
    }
    if (result.status != wire_status::ok)
    {
        return error::invalid_argument;
    }
    m_tx_size = result.size;
    m_tx_consumed = 0;
    return error::ok;
}
stream_rpc_status stream_rpc_bridge::reset_rx() noexcept
{
    if (!m_valid)
    {
        return stream_rpc_status::invalid_argument;
    }
    if (m_aborted)
    {
        return stream_rpc_status::stopped;
    }
    return m_decoder.reset() == stream_status::progress ? stream_rpc_status::ok
                                                        : stream_rpc_status::decoder_failure;
}

std::uint64_t stream_rpc_bridge::generation() const noexcept
{
    return m_valid && !m_aborted ? m_generation : 0;
}

std::span<const std::uint8_t> stream_rpc_bridge::tx_view() const noexcept
{
    if (!m_valid || m_aborted)
    {
        return {};
    }
    return m_tx.subspan(m_tx_consumed, m_tx_size - m_tx_consumed);
}

error stream_rpc_bridge::tx_consume(std::size_t bytes) noexcept
{
    if (!m_valid)
    {
        return error::invalid_argument;
    }
    if (m_aborted)
    {
        return error::closed;
    }
    if (bytes > m_tx_size - m_tx_consumed)
    {
        return error::invalid_argument;
    }
    m_tx_consumed += bytes;
    if (m_tx_consumed == m_tx_size)
    {
        m_tx_consumed = 0;
        m_tx_size = 0;
    }
    return error::ok;
}

error stream_rpc_bridge::send_request(std::uint64_t generation, std::uint32_t contract_id,
                                      std::span<const std::uint8_t> local_frame) noexcept
{
    if (!m_valid)
    {
        return error::invalid_argument;
    }
    if (m_aborted)
    {
        return error::closed;
    }
    if (generation != m_generation)
    {
        return error::stale_generation;
    }
    if (m_tx_size != 0)
    {
        return error::full;
    }
    const request_view request = decode_request(local_frame);
    if (request.status != rpc_status::ok)
    {
        return error::invalid_argument;
    }
    if (request.key.generation != m_generation)
    {
        return error::stale_generation;
    }
    const wire_encode_result encoded =
        encode_wire({wire_kind::request, request.key.generation, request.key.id, contract_id},
                    request.payload, m_tx, m_max_payload);
    if (encoded.status == wire_status::insufficient_capacity)
    {
        return error::insufficient_capacity;
    }
    if (encoded.status != wire_status::ok)
    {
        return error::invalid_argument;
    }
    m_tx_size = encoded.size;
    m_tx_consumed = 0;
    return error::ok;
}

void stream_rpc_bridge::dispatch(rpc_tracker &tracker, const wire_decode_result &frame,
                                 stream_rpc_feed_result &result) noexcept
{
    if (frame.metadata.kind == wire_kind::notification)
    {
        if (frame.metadata.generation != m_generation)
        {
            ++result.counts.stale_generation;
            return;
        }
        if (frame.metadata.correlation != 0 || frame.metadata.contract_id == 0)
        {
            ++result.counts.malformed_notification;
            return;
        }
        const auto disposition =
            m_notifications.receive
                ? m_notifications.receive(m_notifications.context, frame.metadata.contract_id,
                                          frame.payload)
                : notification_disposition::rejected;
        if (disposition == notification_disposition::accepted)
        {
            ++result.counts.notifications_accepted;
        }
        else if (disposition == notification_disposition::backpressure)
        {
            ++result.counts.notification_backpressure;
            result.status = stream_rpc_status::backpressure;
        }
        else
        {
            ++result.counts.notifications_rejected;
        }
        return;
    }
    if (frame.metadata.kind != wire_kind::response)
    {
        ++result.counts.wrong_kind;
        return;
    }
    if (frame.metadata.generation != m_generation)
    {
        ++result.counts.stale_generation;
        return;
    }
    if (frame.payload.size() < 4 || frame.payload.size() - 4 > k_rpc_response_capacity ||
        frame.metadata.correlation == 0)
    {
        ++result.counts.malformed_response;
        return;
    }
    std::uint32_t remote_status = 0;
    for (std::size_t i = 0; i < 4; ++i)
    {
        remote_status |= static_cast<std::uint32_t>(frame.payload[i]) << (i * 8U);
    }
    result.last_rpc_status = tracker.accept_response(
        {frame.metadata.generation, frame.metadata.correlation}, frame.metadata.contract_id,
        remote_status, frame.payload.subspan(4));
    switch (result.last_rpc_status)
    {
    case rpc_status::ok:
        ++result.counts.completed;
        break;
    case rpc_status::stale_generation:
        ++result.counts.stale_generation;
        break;
    case rpc_status::late_response:
        ++result.counts.late_response;
        break;
    case rpc_status::duplicate_response:
        ++result.counts.duplicate_response;
        break;
    case rpc_status::unknown_request:
        ++result.counts.unknown_request;
        break;
    case rpc_status::contract_mismatch:
        ++result.counts.contract_mismatch;
        break;
    default:
        ++result.counts.other_rpc_rejection;
        break;
    }
}

stream_rpc_feed_result stream_rpc_bridge::feed(rpc_tracker &tracker,
                                               std::span<const std::uint8_t> input,
                                               std::size_t byte_budget,
                                               std::size_t frame_budget) noexcept
{
    if (!m_valid || (!input.empty() && input.data() == nullptr))
    {
        return {stream_rpc_status::invalid_argument};
    }
    if (m_aborted)
    {
        return {stream_rpc_status::stopped};
    }
    stream_rpc_feed_result result{stream_rpc_status::ok};
    while (result.frames < frame_budget)
    {
        const stream_result decoded =
            m_decoder.feed(input.subspan(result.consumed), byte_budget - result.consumed);
        if (decoded.status == stream_status::invalid_argument)
        {
            result.status = stream_rpc_status::invalid_argument;
            return result;
        }
        result.consumed += decoded.consumed;
        result.counts.parser_rejections += decoded.rejected;
        if (decoded.status != stream_status::frame_ready)
        {
            return result;
        }
        dispatch(tracker, decoded.frame, result);
        ++result.frames;
        if (result.status == stream_rpc_status::backpressure)
        {
            return result;
        }
        // accept_response copied application bytes before the decoder view expires.
        if (m_decoder.consume() != stream_status::progress)
        {
            result.status = stream_rpc_status::decoder_failure;
            return result;
        }
    }
    return result;
}

stream_rpc_status stream_rpc_bridge::abort(rpc_tracker &tracker) noexcept
{
    tracker.transport_failed();
    m_aborted = true;
    m_tx_size = 0;
    m_tx_consumed = 0;
    return m_decoder.reset() == stream_status::progress && m_valid
               ? stream_rpc_status::ok
               : stream_rpc_status::invalid_argument;
}
} // namespace aether::core

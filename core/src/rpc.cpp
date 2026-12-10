// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"

#include <limits>

namespace aether::core
{
namespace
{
void encode(std::uint8_t* output, std::uint64_t value, std::size_t size) noexcept
{
    for (std::size_t i = 0; i < size; ++i)
    {
        output[i] = static_cast<std::uint8_t>(value & 0xffU);
        value >>= 8U;
    }
}

std::uint64_t decode(const std::uint8_t* input, std::size_t size) noexcept
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; ++i)
    {
        value |= static_cast<std::uint64_t>(input[i]) << (i * 8U);
    }
    return value;
}

bool valid_bytes(std::span<const std::uint8_t> bytes, std::size_t maximum) noexcept
{
    return bytes.size() <= maximum && (bytes.empty() || bytes.data() != nullptr);
}

completion_result metadata(const rpc_state state, const std::uint32_t remote_status,
                           const std::size_t size) noexcept
{
    return {state == rpc_state::pending ? rpc_status::pending : rpc_status::ok, state,
            remote_status, size};
}
} // namespace

request_view decode_request(std::span<const std::uint8_t> frame) noexcept
{
    if (!valid_bytes(frame, k_inline_capacity) || frame.size() < k_rpc_request_prefix)
    {
        return {rpc_status::invalid_argument};
    }
    const request_key key{decode(frame.data(), 8), decode(frame.data() + 8, 8)};
    if (key.generation == 0 || key.id == 0)
    {
        return {rpc_status::invalid_argument};
    }
    return {rpc_status::ok, key, frame.subspan(k_rpc_request_prefix)};
}

error send_response(message_sender output, std::uint64_t output_generation,
                    std::uint32_t contract_id, request_key request, std::uint32_t remote_status,
                    std::span<const std::uint8_t> payload) noexcept
{
    if (!valid_bytes(payload, k_rpc_response_capacity) || request.generation == 0 ||
        request.id == 0)
    {
        return error::invalid_argument;
    }
    std::uint8_t frame[k_inline_capacity];
    encode(frame, request.generation, 8);
    encode(frame + 8, request.id, 8);
    encode(frame + k_rpc_request_prefix, remote_status, 4);
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        frame[k_rpc_response_prefix + i] = payload[i];
    }
    return output.send(output_generation, contract_id,
                       {frame, k_rpc_response_prefix + payload.size()});
}

error send_response(channel& output, std::uint64_t output_generation, std::uint32_t contract_id,
                    request_key request, std::uint32_t remote_status,
                    std::span<const std::uint8_t> payload) noexcept
{
    return send_response(as_sender(output), output_generation, contract_id, request, remote_status,
                         payload);
}

rpc_tracker::rpc_tracker(message_sender outgoing, std::span<pending_request> entries,
                         std::uint64_t first_request_id) noexcept
    : m_outgoing(outgoing)
    , m_entries(entries)
    , m_generation(outgoing.generation())
    , m_next_id(first_request_id)
{
}

rpc_tracker::rpc_tracker(channel& outgoing, std::span<pending_request> entries,
                         std::uint64_t first_request_id) noexcept
    : rpc_tracker(as_sender(outgoing), entries, first_request_id)
{
}

bool rpc_tracker::valid() const noexcept
{
    return m_outgoing.valid() && m_generation != 0 && !m_entries.empty() &&
           m_entries.data() != nullptr && m_next_id != 0;
}

pending_request* rpc_tracker::find(request_key key) noexcept
{
    for (pending_request& entry : m_entries)
    {
        if (entry.m_state != rpc_state::vacant && entry.m_key.generation == key.generation &&
            entry.m_key.id == key.id)
        {
            return &entry;
        }
    }
    return nullptr;
}

const pending_request* rpc_tracker::find(request_key key) const noexcept
{
    for (const pending_request& entry : m_entries)
    {
        if (entry.m_state != rpc_state::vacant && entry.m_key.generation == key.generation &&
            entry.m_key.id == key.id)
        {
            return &entry;
        }
    }
    return nullptr;
}

rpc_status rpc_tracker::check_key(request_key key) const noexcept
{
    if (!valid() || key.id == 0 || key.generation == 0)
    {
        return rpc_status::invalid_argument;
    }
    return key.generation == m_generation ? rpc_status::ok : rpc_status::stale_generation;
}

submission_result rpc_tracker::submit(std::uint32_t contract_id,
                                      std::span<const std::uint8_t> payload,
                                      rpc_deadline deadline) noexcept
{
    if (!valid() || !valid_bytes(payload, k_rpc_request_capacity))
    {
        return {rpc_status::invalid_argument};
    }
    if (m_stopped)
    {
        return {rpc_status::stopped};
    }
    if (m_outgoing.generation() != m_generation)
    {
        return {rpc_status::stale_generation};
    }
    if (m_exhausted)
    {
        return {rpc_status::identity_exhausted};
    }
    pending_request* available = nullptr;
    for (pending_request& entry : m_entries)
    {
        if (entry.m_state == rpc_state::vacant)
        {
            available = &entry;
            break;
        }
    }
    if (available == nullptr)
    {
        return {rpc_status::full};
    }
    std::uint8_t frame[k_inline_capacity];
    encode(frame, m_generation, 8);
    encode(frame + 8, m_next_id, 8);
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        frame[k_rpc_request_prefix + i] = payload[i];
    }
    const error sent =
        m_outgoing.send(m_generation, contract_id, {frame, k_rpc_request_prefix + payload.size()});
    if (sent != error::ok)
    {
        return {rpc_status::transport_rejected, {}, sent};
    }
    available->m_key = {m_generation, m_next_id};
    available->m_contract_id = contract_id;
    available->m_deadline = deadline;
    available->m_state = rpc_state::pending;
    available->m_remote_status = 0;
    available->m_size = 0;
    if (m_next_id == std::numeric_limits<std::uint64_t>::max())
    {
        m_exhausted = true;
    }
    else
    {
        ++m_next_id;
    }
    return {rpc_status::ok, available->m_key};
}

rpc_status rpc_tracker::accept_response(std::uint32_t contract_id,
                                        std::span<const std::uint8_t> frame) noexcept
{
    if (!valid_bytes(frame, k_inline_capacity) || frame.size() < k_rpc_response_prefix)
    {
        return rpc_status::invalid_argument;
    }
    const request_key key{decode(frame.data(), 8), decode(frame.data() + 8, 8)};
    return accept_response(key, contract_id,
                           static_cast<std::uint32_t>(decode(frame.data() + 16, 4)),
                           frame.subspan(k_rpc_response_prefix));
}

rpc_status rpc_tracker::accept_response(request_key key, std::uint32_t contract_id,
                                        std::uint32_t remote_status,
                                        std::span<const std::uint8_t> payload) noexcept
{
    if (!valid_bytes(payload, k_rpc_response_capacity))
    {
        return rpc_status::invalid_argument;
    }
    const rpc_status status = check_key(key);
    if (status != rpc_status::ok)
    {
        return status;
    }
    pending_request* entry = find(key);
    if (entry == nullptr)
    {
        return rpc_status::unknown_request;
    }
    if (entry->m_contract_id != contract_id)
    {
        return rpc_status::contract_mismatch;
    }
    if (entry->m_state != rpc_state::pending)
    {
        return entry->m_state == rpc_state::responded ? rpc_status::duplicate_response
                                                      : rpc_status::late_response;
    }
    entry->m_remote_status = remote_status;
    entry->m_size = payload.size();
    for (std::size_t i = 0; i < entry->m_size; ++i)
    {
        entry->m_payload[i] = payload[i];
    }
    entry->m_state = rpc_state::responded;
    return rpc_status::ok;
}

completion_result rpc_tracker::poll(request_key key) const noexcept
{
    const rpc_status status = check_key(key);
    if (status != rpc_status::ok)
    {
        return {status};
    }
    const pending_request* entry = find(key);
    if (entry == nullptr)
    {
        return {rpc_status::unknown_request};
    }
    return metadata(entry->m_state, entry->m_remote_status, entry->m_size);
}

completion_result rpc_tracker::take(request_key key, std::span<std::uint8_t> output) noexcept
{
    const completion_result result = poll(key);
    if (result.status != rpc_status::ok)
    {
        return result;
    }
    if (!output.empty() && output.data() == nullptr)
    {
        return {rpc_status::invalid_argument};
    }
    if (output.size() < result.size)
    {
        return {rpc_status::insufficient_capacity};
    }
    pending_request* entry = find(key);
    for (std::size_t i = 0; i < result.size; ++i)
    {
        output[i] = entry->m_payload[i];
    }
    entry->m_state = rpc_state::vacant;
    return result;
}

rpc_status rpc_tracker::cancel(request_key key) noexcept
{
    const rpc_status status = check_key(key);
    if (status != rpc_status::ok)
    {
        return status;
    }
    pending_request* entry = find(key);
    if (entry == nullptr)
    {
        return rpc_status::unknown_request;
    }
    if (entry->m_state == rpc_state::pending)
    {
        entry->m_state = rpc_state::cancelled;
    }
    return rpc_status::ok;
}

rpc_status rpc_tracker::expire(std::uint64_t now) noexcept
{
    if (!valid())
    {
        return rpc_status::invalid_argument;
    }
    if (m_has_tick && now < m_last_tick)
    {
        return rpc_status::clock_regressed;
    }
    m_last_tick = now;
    m_has_tick = true;
    for (pending_request& entry : m_entries)
    {
        if (entry.m_state == rpc_state::pending && entry.m_deadline.enabled &&
            now >= entry.m_deadline.tick)
        {
            entry.m_state = rpc_state::timed_out;
        }
    }
    return rpc_status::ok;
}

void rpc_tracker::stop(rpc_state reason) noexcept
{
    m_stopped = true;
    if (!valid())
    {
        return;
    }
    for (pending_request& entry : m_entries)
    {
        if (entry.m_state == rpc_state::pending)
        {
            entry.m_state = reason;
        }
    }
}

void rpc_tracker::shutdown() noexcept
{
    stop(rpc_state::shutdown);
}

void rpc_tracker::transport_failed() noexcept
{
    stop(rpc_state::transport_failure);
}
} // namespace aether::core

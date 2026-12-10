// SPDX-License-Identifier: MIT
#include "aether/transports/linux_service.hpp"

#include <limits>
namespace aether::transports
{
bool linux_service::routed(std::span<const std::uint32_t> routes, std::uint32_t id) const noexcept
{
    for (const auto route : routes)
        if (route == id)
            return true;
    return false;
}
linux_service::linux_service(std::span<service_slot> slots, std::span<const std::uint32_t> requests,
                             std::span<const std::uint32_t> notifications, service_handler handler,
                             service_options options) noexcept
    : m_slots(slots)
    , m_requests(requests)
    , m_notifications(notifications)
    , m_handler(handler)
    , m_options(options)
{
    m_valid = slots.data() && !slots.empty() && handler.request && options.max_clients > 0 &&
              options.max_clients <= slots.size() && options.handshake_timeout_ns > 0 &&
              options.channel_capacity > 0 && options.channel_capacity <= 65536 &&
              (options.channel_capacity & (options.channel_capacity - 1)) == 0 &&
              (requests.empty() || requests.data()) &&
              (notifications.empty() || notifications.data());
    if (!m_valid)
        return;
    for (std::size_t i = 0; i < requests.size(); ++i)
    {
        if (requests[i] == 0 || routed(notifications, requests[i]))
            m_valid = false;
        for (std::size_t j = 0; j < i; ++j)
            if (requests[i] == requests[j])
                m_valid = false;
    }
    for (std::size_t i = 0; i < notifications.size(); ++i)
    {
        if (notifications[i] == 0)
            m_valid = false;
        for (std::size_t j = 0; j < i; ++j)
            if (notifications[i] == notifications[j])
                m_valid = false;
    }
    for (auto& slot : slots)
        if (slot.active || slot.connection.state() != ipc_state::closed)
            m_valid = false;
}
linux_service::~linux_service()
{
    m_listener.close();
    if (m_valid)
        for (auto& slot : m_slots)
            if (slot.active)
                close(slot, true);
}
service_status linux_service::start(std::string_view name, std::uint64_t first_generation) noexcept
{
    if (!m_valid || first_generation == 0 || first_generation <= m_last_generation)
        return service_status::invalid_argument;
    if (m_running || m_draining || m_active)
        return service_status::invalid_state;
    if (m_listener.open(name) != ipc_status::ok)
        return service_status::system_error;
    m_next_generation = first_generation;
    m_exhausted = false;
    m_running = true;
    return service_status::ok;
}
service_status linux_service::set_max_clients(std::size_t limit) noexcept
{
    if (!m_valid || limit == 0 || limit > m_slots.size())
        return service_status::invalid_argument;
    m_options.max_clients = limit;
    return service_status::ok;
}
void linux_service::close(service_slot& slot, bool forced) noexcept
{
    if (slot.pending)
        ++m_counts.responses_abandoned;
    if (forced)
        ++m_counts.forced_closes;
    slot.connection.close();
    slot.active = false;
    slot.pending = false;
    slot.shutdown_sent = false;
    --m_active;
    ++m_counts.disconnected;
}
void linux_service::flush(service_slot& slot) noexcept
{
    if (!slot.pending)
        return;
    const auto result =
        core::send_response(slot.connection.sender(), slot.connection.generation(), slot.contract,
                            slot.request, slot.remote_status, {slot.response, slot.response_size});
    if (result == core::error::ok)
    {
        slot.pending = false;
        ++m_counts.responses_sent;
    }
    else if (result == core::error::full)
        ++m_counts.response_backpressure;
    else
        close(slot, false);
}
service_progress linux_service::progress(std::uint64_t now, std::size_t session_budget,
                                         std::size_t request_budget) noexcept
{
    service_progress result;
    if (!m_valid || now < m_now ||
        now > std::numeric_limits<std::uint64_t>::max() - m_options.handshake_timeout_ns)
        return {service_status::invalid_argument};
    m_now = now;
    if (!m_running && !m_draining)
        return {service_status::stopped};
    if (m_running && !m_exhausted && m_active < m_options.max_clients && session_budget)
    {
        for (auto& slot : m_slots)
        {
            if (slot.active)
                continue;
            const peer_policy policy{
                this, [](void* context, peer_identity peer) noexcept
                {
                    const auto& self = *static_cast<linux_service*>(context);
                    return (!self.m_options.restrict_uid ||
                            peer.uid == self.m_options.allowed_uid) &&
                           (!self.m_options.additional_policy.authorize ||
                            self.m_options.additional_policy.authorize(
                                self.m_options.additional_policy.context, peer));
                }};
            const auto status =
                m_listener.accept(slot.connection, {m_options.channel_capacity, m_next_generation},
                                  policy, now + m_options.handshake_timeout_ns);
            if (status != ipc_status::ok && status != ipc_status::pending)
                ++m_counts.handshake_rejected;
            if (slot.connection.state() != ipc_state::closed)
            {
                slot.active = true;
                slot.pending = false;
                slot.shutdown_sent = false;
                ++m_active;
                ++m_counts.accepted;
                m_last_generation = m_next_generation;
                if (m_next_generation == std::numeric_limits<std::uint64_t>::max())
                    m_exhausted = true;
                else
                    ++m_next_generation;
            }
            break;
        }
    }
    const auto limit = session_budget < m_slots.size() ? session_budget : m_slots.size();
    const auto start = m_cursor;
    // A full maintenance scan must still rotate the next dispatch opportunity.
    if (limit != 0)
        m_cursor = (m_cursor + (limit == m_slots.size() ? 1 : limit)) % m_slots.size();
    for (std::size_t examined = 0; examined < limit; ++examined)
    {
        const auto index = (start + examined) % m_slots.size();
        auto& slot = m_slots[index];
        if (!slot.active)
            continue;
        ++result.sessions;
        if (m_draining && now >= m_stop_deadline)
        {
            close(slot, true);
            continue;
        }
        const auto status = slot.connection.progress(now);
        if (status != ipc_status::ok && status != ipc_status::pending)
        {
            close(slot, false);
            continue;
        }
        if (slot.connection.state() != ipc_state::ready)
            continue;
        const auto wake = slot.connection.consume_wake();
        if (wake != ipc_status::ok && wake != ipc_status::pending)
        {
            close(slot, false);
            continue;
        }
        flush(slot);
        if (!slot.active)
            continue;
        if (m_draining)
        {
            if (!slot.pending && !slot.shutdown_sent)
            {
                const auto closed = slot.connection.shutdown_send();
                if (closed.publication == shared_status::ok)
                    slot.shutdown_sent = true;
                else
                    close(slot, false);
            }
            continue;
        }
        if (slot.pending || result.requests >= request_budget)
            continue;
        std::uint8_t bytes[64]{};
        const auto incoming = slot.connection.receive(bytes);
        if (incoming.status == shared_status::empty)
            continue;
        if (incoming.status != shared_status::ok)
        {
            close(slot, false);
            continue;
        }
        ++result.requests;
        (void)slot.connection.notify_peer(); // Freed request capacity may unblock a producer.
        const auto request = core::decode_request({bytes, incoming.size});
        if (request.status != core::rpc_status::ok ||
            request.key.generation != slot.connection.generation() || incoming.contract_id == 0 ||
            routed(m_notifications, incoming.contract_id))
        {
            ++m_counts.malformed;
            continue;
        }
        slot.request = request.key;
        slot.contract = incoming.contract_id;
        slot.response_size = 0;
        if (!routed(m_requests, incoming.contract_id))
        {
            slot.remote_status = 0x80000001U;
            ++m_counts.unknown_contract;
        }
        else
        {
            const auto reply = m_handler.request(
                m_handler.context, {index, slot.connection.generation(), slot.connection.peer()},
                incoming.contract_id, request.payload, {slot.response, sizeof(slot.response)});
            ++m_counts.requests;
            if (reply.status == dispatch_status::unknown_contract)
            {
                slot.remote_status = 0x80000001U;
                ++m_counts.unknown_contract;
            }
            else if (reply.status != dispatch_status::ok || reply.size > sizeof(slot.response) ||
                     reply.application_status > 0x7fffffffU)
                slot.remote_status = 0x80000002U;
            else
            {
                slot.remote_status = reply.application_status;
                slot.response_size = reply.size;
            }
        }
        slot.pending = true;
        flush(slot);
    }
    if (m_draining && m_active == 0)
        m_draining = false;
    return result;
}
service_status linux_service::stop(std::uint64_t now, std::uint64_t deadline) noexcept
{
    if (!m_valid || now < m_now || deadline < now)
        return service_status::invalid_argument;
    if (!m_running && !m_draining)
        return service_status::stopped;
    m_now = now;
    m_running = false;
    m_stop_deadline = m_draining && m_stop_deadline < deadline ? m_stop_deadline : deadline;
    m_draining = true;
    m_listener.close();
    return service_status::ok;
}
broadcast_result linux_service::broadcast(std::uint32_t contract,
                                          std::span<const std::uint8_t> payload,
                                          std::span<broadcast_delivery> deliveries) noexcept
{
    if (!m_valid || !routed(m_notifications, contract) || payload.size() > 64 ||
        (!payload.empty() && !payload.data()))
        return {service_status::invalid_argument};
    if (!m_running)
        return {service_status::stopped};
    if (deliveries.size() < m_slots.size() || !deliveries.data())
        return {service_status::insufficient_results};
    broadcast_result result;
    for (std::size_t i = 0; i < m_slots.size(); ++i)
    {
        auto& delivery = deliveries[i];
        delivery = {};
        auto& slot = m_slots[i];
        if (!slot.active || slot.connection.state() != ipc_state::ready)
            continue;
        delivery.matched = true;
        delivery.peer = {i, slot.connection.generation(), slot.connection.peer()};
        ++result.matched;
        if (slot.pending)
            delivery.publication = shared_status::full;
        else
        {
            const auto sent = slot.connection.send(contract, payload);
            delivery.publication = sent.publication;
            delivery.notification = sent.notification;
        }
        if (delivery.publication == shared_status::ok)
            ++result.delivered;
        else
            ++result.rejected;
    }
    return result;
}
int linux_service::listener_handle() const noexcept
{
    return m_listener.native_handle();
}
service_session_view linux_service::session(std::size_t index) const noexcept
{
    if (!m_valid || index >= m_slots.size())
        return {};
    const auto& slot = m_slots[index];
    return {slot.active,
            slot.connection.generation(),
            slot.connection.state(),
            slot.connection.control_handle(),
            slot.connection.wake_handle(),
            slot.connection.control_events()};
}
std::size_t linux_service::active_clients() const noexcept
{
    return m_active;
}
bool linux_service::stopped() const noexcept
{
    return !m_running && !m_draining && m_active == 0;
}
service_counts linux_service::counts() const noexcept
{
    return m_counts;
}
} // namespace aether::transports

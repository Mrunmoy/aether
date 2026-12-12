// SPDX-License-Identifier: MIT
#include "workload.hpp"

#include "c_codec.h"
#include "measurement_core.hpp"

#include <limits>
namespace aether::qualification::h743
{
using namespace core;
namespace typed = aether::generated::measurement;
#define REQUIRE(x)                                                                                 \
    do                                                                                             \
    {                                                                                              \
        if (!require((x), __LINE__))                                                               \
            return false;                                                                          \
    } while (false)
mixed_workload::mixed_workload(platform hooks) noexcept
    : m_platform(hooks)
    , m_registry(m_endpoints, {this, authorize_endpoint, native_notify})
    , m_ledger(m_resources, m_leases, {this, authorize_buffer, reclaim_buffer})
{
}
bool mixed_workload::require(bool condition, std::uint32_t line) noexcept
{
    if (!condition && m_counts.fault_line == 0)
        m_counts.fault_line = line;
    return condition;
}
endpoint_status mixed_workload::authorize_endpoint(void*, std::uint64_t caller, std::uint64_t owner,
                                                   endpoint_operation) noexcept
{
    return caller >= 1 && caller <= 2 && owner >= 1 && owner <= 2
               ? endpoint_status::ok
               : endpoint_status::permission_denied;
}
endpoint_status mixed_workload::native_notify(void* p, endpoint_handle handle) noexcept
{
    auto& self = *static_cast<mixed_workload*>(p);
    ++self.m_counts.native_signals;
    if (self.m_platform.notify)
        self.m_platform.notify(self.m_platform.context, handle.index == self.m_handles[0].index
                                                            ? role::client
                                                            : role::server);
    return endpoint_status::ok;
}
ownership_status mixed_workload::authorize_buffer(void* p, std::uint64_t caller,
                                                  std::uint64_t owner, std::uint64_t borrower,
                                                  buffer_descriptor,
                                                  ownership_operation operation) noexcept
{
    auto& self = *static_cast<mixed_workload*>(p);
    if (operation == ownership_operation::retire_borrower)
        return caller == 1 && borrower == 3 && self.m_retirement_allowed
                   ? ownership_status::ok
                   : ownership_status::permission_denied;
    if (operation == ownership_operation::release_lease)
    {
        if (caller != owner && caller != borrower)
            return ownership_status::permission_denied;
        ++self.m_counts.lease_releases;
    }
    else if (caller != owner)
        return ownership_status::permission_denied;
    if (operation == ownership_operation::borrow)
        ++self.m_counts.borrows;
    return ownership_status::ok;
}
ownership_status mixed_workload::reclaim_buffer(void* p, buffer_descriptor) noexcept
{
    auto& self = *static_cast<mixed_workload*>(p);
    if (self.m_reclaim_failure)
    {
        self.m_reclaim_failure = false;
        return ownership_status::reclaim_failed;
    }
    ++self.m_counts.reclaims;
    return ownership_status::ok;
}
bool mixed_workload::signal(role actor) noexcept
{
    REQUIRE(m_registry.notify(1, m_handles[static_cast<unsigned>(actor)]) == endpoint_status::ok);
    return true;
}
bool mixed_workload::step(role actor, std::uint64_t now) noexcept
{
    if (m_counts.fault_line || m_finished)
        return false;
    REQUIRE(!m_started || now >= m_counts.last_tick);
    if (!m_started)
    {
        m_counts.first_tick = now;
        m_started = true;
    }
    m_counts.last_tick = now;
    if (actor == role::client)
    {
        ++m_counts.client_steps;
        return client(now);
    }
    ++m_counts.server_steps;
    return server();
}
void mixed_workload::record_rpc(unsigned index, std::uint64_t now) noexcept
{
    if (!m_platform.cycles)
        return;
    const auto elapsed =
        static_cast<std::uint32_t>(m_platform.cycles(m_platform.context) - m_rpc_begin[index]);
    const auto ticks = now - m_rpc_tick[index];
    unsigned histogram_bin = 0;
    for (auto remaining = ticks; remaining != 0; remaining >>= 1U)
        ++histogram_bin;
    ++m_rpc_tick_histogram[histogram_bin];
    ++m_timings.rpc_count;
    m_timings.rpc_cycles += elapsed;
    if (elapsed > m_timings.rpc_max_cycles)
        m_timings.rpc_max_cycles = elapsed;
    if (ticks > m_timings.rpc_max_ticks)
        m_timings.rpc_max_ticks = ticks;
    if (m_rpc_sample_count < 128)
        m_rpc_samples[m_rpc_sample_count++] = {m_keys[index].id, ticks, elapsed};
}
void mixed_workload::record_fanout(std::uint32_t begin, const publication_result& result) noexcept
{
    if (!m_platform.cycles)
        return;
    const auto elapsed = static_cast<std::uint32_t>(m_platform.cycles(m_platform.context) - begin);
    unsigned histogram_bin = 0;
    for (auto remaining = elapsed; remaining != 0; remaining >>= 1U)
        ++histogram_bin;
    ++m_fanout_cycle_histogram[result.rejected ? 1 : 0][histogram_bin];
    ++m_timings.fanout_count;
    m_timings.fanout_cycles += elapsed;
    if (elapsed > m_timings.fanout_max_cycles)
        m_timings.fanout_max_cycles = elapsed;
    if (m_fanout_sample_count < 128)
        m_fanout_samples[m_fanout_sample_count++] = {elapsed,
                                                     static_cast<std::uint32_t>(result.delivered),
                                                     static_cast<std::uint32_t>(result.rejected)};
}
bool mixed_workload::client(std::uint64_t now) noexcept
{
    if (m_phase == 0)
    {
        REQUIRE(now < std::numeric_limits<std::uint64_t>::max());
        REQUIRE(m_counts.rounds < (std::numeric_limits<std::uint32_t>::max() - 4ULL) / 4ULL);
        for (unsigned i = 0; i < 2; ++i)
        {
            const auto endpoint = m_registry.register_endpoint(1, i + 1);
            REQUIRE(endpoint.status == endpoint_status::ok);
            m_handles[i] = endpoint.handle;
            ++m_counts.endpoint_registrations;
        }
        m_deadline = now + 1;
        m_sent = m_received = m_prepared = 0;
        m_blocked = m_probe_done = m_retry_pending = false;
        for (unsigned i = 0; i < 4; ++i)
        {
            m_values[i] = static_cast<std::uint32_t>(m_counts.rounds * 4 + i + 1);
            typed::exchange_request request{{m_values[i], m_values[i] ^ 0xa531U}};
            std::uint8_t bytes[14];
            const auto encoded = typed::encode_exchange_request(request, bytes);
            REQUIRE(encoded.status == typed::codec_status::ok && encoded.size == sizeof(bytes));
            m_rpc_tick[i] = now;
            if (m_platform.cycles)
                m_rpc_begin[i] = m_platform.cycles(m_platform.context);
            const auto accepted = m_rpc.submit(77, bytes, {i == 1, m_deadline});
            REQUIRE(accepted.status == rpc_status::ok);
            m_keys[i] = accepted.key;
            ++m_counts.submitted;
        }
        REQUIRE(m_rpc.submit(77, {}).status == rpc_status::full);
        ++m_counts.request_full;
        REQUIRE(m_rpc.cancel(m_keys[0]) == rpc_status::ok);
        ++m_counts.cancelled;
        m_phase = 1;
        const auto before = m_counts.native_signals;
        REQUIRE(signal(role::server) && signal(role::server));
        REQUIRE(m_counts.native_signals == before + 1);
        ++m_counts.coalesced;
        return true;
    }
    if (m_phase == 1)
    {
        if (now < m_deadline || m_prepared != 4)
            return true;
        REQUIRE(m_rpc.expire(now) == rpc_status::ok);
        REQUIRE(m_rpc.poll(m_keys[1]).state == rpc_state::timed_out);
        ++m_counts.expired;
        m_phase = 2;
        return signal(role::server);
    }
    REQUIRE(m_registry.acknowledge(1, m_handles[0]) == endpoint_status::ok);
    std::uint8_t bytes[64];
    const auto input = m_responses.receive(1, bytes);
    if (input.status == error::empty)
        return true;
    REQUIRE(input.status == error::ok && input.contract_id == 77);
    const auto result = m_rpc.accept_response(77, {bytes, input.size});
    REQUIRE(result == (m_received < 2 ? rpc_status::ok : rpc_status::late_response));
    if (result == rpc_status::late_response)
        ++m_counts.late;
    else
        record_rpc(3 - m_received, now);
    ++m_received;
    m_blocked = false;
    REQUIRE(signal(role::server));
    if (m_received != 4)
        return true;
    for (unsigned i = 0; i < 4; ++i)
    {
        if (i >= 2)
        {
            REQUIRE(m_rpc.take(m_keys[i], {}).status == rpc_status::insufficient_capacity);
            ++m_counts.short_outputs;
        }
        const auto completed = m_rpc.take(m_keys[i], bytes);
        REQUIRE(completed.status == rpc_status::ok);
        REQUIRE(completed.state == (i == 0   ? rpc_state::cancelled
                                    : i == 1 ? rpc_state::timed_out
                                             : rpc_state::responded));
        if (i >= 2)
        {
            typed::exchange_response response{};
            REQUIRE(typed::decode_exchange_response({bytes, completed.size}, response) ==
                    typed::codec_status::ok);
            REQUIRE(response.result.sequence == m_values[i] &&
                    response.result.checksum == (m_values[i] ^ 0xa531U ^ 0x1357U));
            ++m_counts.responded;
        }
    }
    REQUIRE(ownership_round());
    for (unsigned i = 0; i < 2; ++i)
    {
        REQUIRE(m_registry.unregister_endpoint(1, m_handles[i]) == endpoint_status::ok);
        ++m_counts.endpoint_removals;
        REQUIRE(m_registry.notify(1, m_handles[i]) == endpoint_status::stale_handle);
        ++m_counts.stale_endpoints;
    }
    REQUIRE(m_requests.pending() == 0 && m_responses.pending() == 0);
    ++m_counts.rounds;
    m_phase = 0;
    return true;
}
bool mixed_workload::server() noexcept
{
    if (m_phase == 0 || m_blocked)
        return true;
    REQUIRE(m_registry.acknowledge(2, m_handles[1]) == endpoint_status::ok);
    if (m_phase == 1)
    {
        if (m_prepared == 4)
            return true;
        std::uint8_t bytes[64];
        const auto input = m_requests.receive(1, bytes);
        REQUIRE(input.status == error::ok && input.contract_id == 77);
        const auto decoded = decode_request({bytes, input.size});
        REQUIRE(decoded.status == rpc_status::ok && decoded.key.id == m_keys[m_prepared].id);
        REQUIRE(h743_c_reply(decoded.payload.data(), decoded.payload.size(), m_reply[m_prepared],
                             14, m_values[m_prepared]) == 1);
        ++m_prepared;
        ++m_counts.handlers;
        if (m_prepared < 4 && m_platform.notify)
            m_platform.notify(m_platform.context, role::server);
        return signal(role::client);
    }
    if (m_sent == 4)
        return true;
    const auto publish = [&]() noexcept
    {
        const auto index = 3 - m_sent;
        return send_response(m_responses, 1, 77, m_keys[index], 0, m_reply[index]);
    };
    REQUIRE(publish() == error::ok);
    ++m_sent;
    if (m_retry_pending)
    {
        ++m_counts.response_retries;
        m_retry_pending = false;
    }
    REQUIRE(signal(role::client));
    if (!m_probe_done)
    {
        REQUIRE(publish() == error::full);
        ++m_counts.response_full;
        m_probe_done = m_retry_pending = true;
    }
    // Prepared outputs remain live; handler is never reexecuted after full.
    m_blocked = true;
    return true;
}
bool mixed_workload::ownership_round() noexcept
{
    using os = ouroboros::status;
    payload_queue::write_reservation cancelled;
    REQUIRE(m_payload_queue.reserve_write(64, &cancelled) == os::k_ok);
    REQUIRE(cancelled.cancel() == os::k_ok);
    payload_queue::write_reservation write;
    REQUIRE(m_payload_queue.reserve_write(64, &write) == os::k_ok);
    auto* payload = write.spans().first.data;
    REQUIRE(write.spans().first.count == 64);
    typed::data_event event{};
    for (unsigned i = 0; i < event.value.bytes.size(); ++i)
        event.value.bytes[i] = static_cast<std::uint8_t>(m_counts.rounds + i);
    const auto encoded = typed::encode_data_event(event, {payload, 64});
    REQUIRE(encoded.status == typed::codec_status::ok && encoded.size == 64);
    REQUIRE(write.commit(64) == os::k_ok);
    payload_queue::write_reservation full;
    REQUIRE(m_payload_queue.reserve_write(1, &full) == os::k_full);
    payload_queue::read_reservation read;
    REQUIRE(m_payload_queue.reserve_read(64, &read) == os::k_ok);
    const auto* m_payload = read.spans().first.data;
    REQUIRE(m_payload == payload);

    const auto fast = typed::data_topic::subscribe(m_publisher, 2, m_fast);
    const auto slow = typed::data_topic::subscribe(m_publisher, 3, m_slow);
    REQUIRE(fast.status == publication_status::ok && slow.status == publication_status::ok);
    const auto resource = m_ledger.register_resource(1, 1, 64);
    REQUIRE(resource.status == ownership_status::ok);
    ++m_counts.resources_registered;
    REQUIRE(m_ledger.register_resource(1, 1, 64).status == ownership_status::full);
    REQUIRE(m_ledger.counts().resources == 1 && m_ledger.counts().producers == 1);
    const auto check_payload = [&](buffer_descriptor descriptor) noexcept
    {
        if (descriptor.index != resource.descriptor.index ||
            descriptor.generation != resource.descriptor.generation || descriptor.offset != 0 ||
            descriptor.length != 64)
            return false;
        typed::data_event decoded{};
        if (typed::data_topic::decode({m_payload, 64}, decoded) != typed::codec_status::ok)
            return false;
        for (unsigned i = 0; i < decoded.value.bytes.size(); ++i)
            if (decoded.value.bytes[i] != static_cast<std::uint8_t>(m_counts.rounds + i))
                return false;
        ++m_counts.payload_checks;
        return true;
    };
    subscriber_delivery outcomes[2];
    auto short_descriptor = resource.descriptor;
    --short_descriptor.length;
    REQUIRE(typed::data_topic::publish(m_publisher, 1, short_descriptor, outcomes).status ==
            publication_status::invalid_argument);
    REQUIRE(m_ledger.counts().leases == 0);
    auto begin = m_platform.cycles ? m_platform.cycles(m_platform.context) : 0;
    auto published = typed::data_topic::publish(m_publisher, 1, resource.descriptor, outcomes);
    record_fanout(begin, published);
    REQUIRE(published.status == publication_status::ok && published.delivered == 2 &&
            published.rejected == 0);
    ++m_counts.publications;
    m_counts.deliveries += 2;
    auto first = typed::data_topic::receive(m_publisher, fast.subscription);
    REQUIRE(first.status == publication_status::ok && check_payload(first.descriptor));
    REQUIRE(m_ledger.release_lease(2, first.lease) == ownership_status::ok);
    begin = m_platform.cycles ? m_platform.cycles(m_platform.context) : 0;
    published = typed::data_topic::publish(m_publisher, 1, resource.descriptor, outcomes);
    record_fanout(begin, published);
    REQUIRE(published.status == publication_status::ok && published.delivered == 1 &&
            published.rejected == 1);
    ++m_counts.publications;
    ++m_counts.deliveries;
    ++m_counts.subscriber_rejections;
    auto held = typed::data_topic::receive(m_publisher, slow.subscription);
    auto live = typed::data_topic::receive(m_publisher, fast.subscription);
    REQUIRE(held.status == publication_status::ok && check_payload(held.descriptor));
    REQUIRE(live.status == publication_status::ok && check_payload(live.descriptor));
    REQUIRE(m_ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    REQUIRE(typed::data_topic::unsubscribe(m_publisher, 1, slow.subscription).removed &&
            typed::data_topic::unsubscribe(m_publisher, 1, fast.subscription).removed);
    m_retirement_allowed = false;
    auto retired = m_ledger.retire_borrower(1, 3);
    REQUIRE(retired.denied == 1 && retired.retired == 0);
    ++m_counts.retire_denied;
    // No borrower/device accesses this held lease after this serialized boundary.
    m_retirement_allowed = true;
    retired = m_ledger.retire_borrower(1, 3);
    REQUIRE(retired.status == ownership_status::ok && retired.retired == 1);
    ++m_counts.retired;
    REQUIRE(m_ledger.counts().resources == 1 && m_ledger.counts().leases == 1);
    m_reclaim_failure = true;
    REQUIRE(m_ledger.release_lease(2, live.lease) == ownership_status::reclaim_failed);
    REQUIRE(m_ledger.counts().pending_reclaims == 1);
    REQUIRE(m_ledger.retry_reclaim(1, resource.descriptor) == ownership_status::ok);
    ++m_counts.reclaim_retries;
    const auto transferable = m_ledger.register_resource(1, 1, 64);
    REQUIRE(transferable.status == ownership_status::ok);
    ++m_counts.resources_registered;
    const auto transferred = m_ledger.transfer_producer(1, 2, transferable.descriptor);
    REQUIRE(transferred.status == ownership_status::ok);
    ++m_counts.transfers;
    REQUIRE(m_ledger.borrow(1, 4, transferable.descriptor).status ==
            ownership_status::stale_handle);
    const auto borrowed = m_ledger.borrow(2, 4, transferred.descriptor);
    REQUIRE(borrowed.status == ownership_status::ok);
    REQUIRE(m_ledger.release_producer(2, transferred.descriptor) == ownership_status::ok);
    REQUIRE(m_ledger.release_lease(4, borrowed.lease) == ownership_status::ok);
    const auto state = m_ledger.counts();
    REQUIRE(state.resources == 0 && state.producers == 0 && state.leases == 0 &&
            state.pending_reclaims == 0);
    REQUIRE(read.release(64) == os::k_ok);
    REQUIRE(m_payload_queue.readable_count() == 0 && m_payload_queue.writable_count() == 64);
    return true;
}
bool mixed_workload::finish() noexcept
{
    if (m_counts.fault_line || m_phase != 0 || m_finished || !m_started)
        return false;
    m_rpc.shutdown();
    m_publisher.shutdown();
    REQUIRE(m_requests.close(1) == error::ok && m_responses.close(1) == error::ok);
    REQUIRE(m_fast.close(1) == error::ok && m_slow.close(1) == error::ok);
    const auto n = m_counts.rounds;
    REQUIRE(n > 0 && m_counts.submitted == 4 * n && m_counts.handlers == 4 * n);
    REQUIRE(m_counts.responded == 2 * n && m_counts.cancelled == n && m_counts.expired == n &&
            m_counts.late == 2 * n);
    REQUIRE(m_counts.request_full == n);
    REQUIRE(m_counts.response_full == n && m_counts.response_retries == n &&
            m_counts.short_outputs == 2 * n);
    REQUIRE(m_counts.resources_registered == 2 * n && m_counts.borrows == 4 * n &&
            m_counts.lease_releases == 3 * n);
    REQUIRE(m_counts.reclaims == 2 * n && m_counts.transfers == n && m_counts.retired == n &&
            m_counts.retire_denied == n && m_counts.reclaim_retries == n);
    REQUIRE(m_counts.publications == 2 * n && m_counts.deliveries == 3 * n &&
            m_counts.subscriber_rejections == n && m_counts.payload_checks == 3 * n);
    REQUIRE(m_counts.endpoint_registrations == 2 * n && m_counts.endpoint_removals == 2 * n &&
            m_counts.stale_endpoints == 2 * n && m_counts.coalesced == n);
    REQUIRE(!m_platform.cycles ||
            (m_timings.rpc_count == 2 * n && m_timings.fanout_count == 2 * n));
    m_finished = true;
    return true;
}
} // namespace aether::qualification::h743

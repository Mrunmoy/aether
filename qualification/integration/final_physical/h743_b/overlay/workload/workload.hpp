// SPDX-License-Identifier: MIT
#pragma once
#include "aether/core/endpoints.hpp"
#include "aether/core/pubsub.hpp"
#include "aether/core/rpc.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
namespace aether::qualification::h743
{
enum class role : unsigned
{
    client,
    server
};
struct counters
{
    std::uint64_t rounds{}, submitted{}, handlers{}, responded{}, cancelled{}, expired{}, late{};
    std::uint64_t request_full{}, response_full{}, response_retries{}, short_outputs{};
    std::uint64_t endpoint_registrations{}, endpoint_removals{}, stale_endpoints{}, coalesced{};
    std::uint64_t native_signals{}, publications{}, deliveries{}, subscriber_rejections{};
    std::uint64_t resources_registered{}, borrows{}, lease_releases{};
    std::uint64_t payload_checks{}, transfers{}, retire_denied{}, retired{}, reclaims{},
        reclaim_retries{};
    std::uint64_t client_steps{}, server_steps{}, first_tick{}, last_tick{};
    std::uint32_t fault_line{};
};
struct rpc_timing
{
    std::uint64_t request_id{}, elapsed_ticks{};
    std::uint32_t cycles{};
};
struct fanout_timing
{
    std::uint32_t cycles{}, delivered{}, rejected{};
};
struct timing_totals
{
    std::uint64_t rpc_count{}, rpc_cycles{}, rpc_max_ticks{}, fanout_count{}, fanout_cycles{};
    std::uint32_t rpc_max_cycles{}, fanout_max_cycles{};
};
struct platform
{
    void* context{};
    void (*notify)(void*, role) noexcept {};
    // Optional wrapping hardware cycle counter; measurement only, never scheduling.
    std::uint32_t (*cycles)(void*) noexcept {};
};
/// All methods AND actual represented payload access require caller serialization.
/// No ISR entry, hidden wait, clock, heap, DMA, cache maintenance or scheduler.
class mixed_workload
{
public:
    explicit mixed_workload(platform hooks) noexcept;
    bool step(role actor, std::uint64_t now) noexcept;
    /// Stop only at a completed-round boundary; false means keep progressing.
    bool finish() noexcept;
    counters snapshot() const noexcept
    {
        return m_counts;
    }
    bool boundary() const noexcept
    {
        return m_phase == 0;
    }

    timing_totals timings() const noexcept
    {
        return m_timings;
    }
    std::span<const rpc_timing> rpc_samples() const noexcept
    {
        return {m_rpc_samples, m_rpc_sample_count};
    }
    std::span<const fanout_timing> fanout_samples() const noexcept
    {
        return {m_fanout_samples, m_fanout_sample_count};
    }

    // Bin zero contains zero; bin i>0 contains [2^(i-1), 2^i-1].
    std::span<const std::uint64_t> rpc_tick_histogram() const noexcept
    {
        return m_rpc_tick_histogram;
    }
    std::span<const std::uint64_t> fanout_cycle_histogram(bool partial) const noexcept
    {
        return m_fanout_cycle_histogram[partial ? 1 : 0];
    }

private:
    std::uint64_t m_rpc_tick_histogram[65]{};
    std::uint64_t m_fanout_cycle_histogram[2][33]{};
    void record_rpc(unsigned index, std::uint64_t now) noexcept;
    void record_fanout(std::uint32_t begin, const core::publication_result&) noexcept;
    timing_totals m_timings{};
    rpc_timing m_rpc_samples[128]{};
    fanout_timing m_fanout_samples[128]{};
    unsigned m_rpc_sample_count{}, m_fanout_sample_count{};
    std::uint32_t m_rpc_begin[4]{};
    std::uint64_t m_rpc_tick[4]{};
    bool require(bool condition, std::uint32_t line) noexcept;
    bool client(std::uint64_t now) noexcept;
    bool server() noexcept;
    bool ownership_round() noexcept;
    bool signal(role actor) noexcept;
    static core::endpoint_status authorize_endpoint(void*, std::uint64_t, std::uint64_t,
                                                    core::endpoint_operation) noexcept;
    static core::endpoint_status native_notify(void*, core::endpoint_handle) noexcept;
    static core::ownership_status authorize_buffer(void*, std::uint64_t, std::uint64_t,
                                                   std::uint64_t, core::buffer_descriptor,
                                                   core::ownership_operation) noexcept;
    static core::ownership_status reclaim_buffer(void*, core::buffer_descriptor) noexcept;
    platform m_platform;
    counters m_counts{};
    core::message_slot m_request_slots[4], m_response_slots[1], m_fast_slots[1], m_slow_slots[1];
    core::channel m_requests{m_request_slots}, m_responses{m_response_slots};
    core::channel m_fast{m_fast_slots}, m_slow{m_slow_slots};
    core::pending_request m_pending[4];
    core::rpc_tracker m_rpc{m_requests, m_pending};
    core::endpoint_entry m_endpoints[2];
    core::endpoint_registry m_registry;
    core::endpoint_handle m_handles[2]{};
    core::resource_entry m_resources[1];
    core::lease_entry m_leases[8];
    core::ownership_ledger m_ledger;
    core::subscription_entry m_subscriptions[2];
    core::publisher m_publisher{m_ledger, m_subscriptions};
    core::request_key m_keys[4]{};
    using payload_queue = ouroboros::spsc_inline<std::uint8_t, 64, ouroboros::single_context,
                                                 ouroboros::compact_layout>;
    payload_queue m_payload_queue;
    std::uint8_t m_reply[4][14]{};
    std::uint32_t m_values[4]{};
    std::uint64_t m_deadline{};
    unsigned m_phase{}, m_prepared{}, m_sent{}, m_received{};
    bool m_started{}, m_finished{}, m_blocked{}, m_probe_done{}, m_retry_pending{};
    bool m_retirement_allowed{}, m_reclaim_failure{};
};
} // namespace aether::qualification::h743

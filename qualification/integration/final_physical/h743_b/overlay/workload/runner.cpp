// SPDX-License-Identifier: MIT
#include "platform.h"
#ifdef AETHER_H743_CPU_PROFILE
#include "profile.h"
#endif
#include "aeolus/aeolus.hpp"
#include "aeolus/platforms/baremetal.hpp"
#include "recovery.hpp"
#include "workload.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#ifndef AETHER_H743_DURATION_SECONDS
#define AETHER_H743_DURATION_SECONDS 10
#endif
#ifndef AETHER_H743_PLATFORM_NAME
#define AETHER_H743_PLATFORM_NAME "unspecified"
#endif
#ifndef AETHER_H743_EXPECTED_CACHE_STATE
#define AETHER_H743_EXPECTED_CACHE_STATE 0
#endif
#ifndef AETHER_H743_REVISION
#define AETHER_H743_REVISION "uncommitted-development"
#endif
namespace
{
using namespace aether::qualification::h743;
alignas(mixed_workload) unsigned char storage[sizeof(mixed_workload)];
mixed_workload* workload{};
bool stopped{}, announced{};
alignas(aeolus::executor) std::byte executor_bytes[sizeof(aeolus::executor)];
aeolus::executor* executor;
aeolus::static_storage<3, 1, 1> executor_storage;
aeolus::source_id role_sources[2], irq_source;
volatile bool executor_ready{};
bool dispatch_okay{};
std::uint64_t irq_callbacks{}, timer_callbacks{}, work_cancelled{}, dispatches{};
void execute_role(aeolus::source_id id, aeolus::event_mask, void*) noexcept
{
    const auto actor = id == role_sources[0] ? role::client : role::server;
    dispatch_okay = workload->step(actor, h743_ticks()) && dispatch_okay;
    ++dispatches;
}
void irq_callback(aeolus::source_id, aeolus::event_mask, void*) noexcept
{
    ++irq_callbacks;
}
void timer_callback(const aeolus::timer_event&, void*) noexcept
{
    ++timer_callbacks;
    if (executor->notify(role_sources[0]) != aeolus::status::ok)
        dispatch_okay = false;
}
recovery_counts recovery;
std::uint32_t recovery_callbacks{}, recovery_cycles{};
void recovery_work(aeolus::work_id, void*) noexcept
{
    const auto start = h743_cycles();
    recovery = verify_recovery();
    recovery_cycles = static_cast<std::uint32_t>(h743_cycles() - start);
    ++recovery_callbacks;
}
void unused_work(aeolus::work_id, void*) noexcept {}
void cancelled_work(aeolus::work_id, void*) noexcept
{
    ++work_cancelled;
}

std::uint64_t start_tick{}, client_cycles{}, server_cycles{}, lock_cycles{};
std::uint32_t maximum_step{}, cpu_start_total{}, cpu_start_idle{};
static_assert(sizeof(AETHER_H743_PLATFORM_NAME) + sizeof(AETHER_H743_REVISION) <= 128);
struct line
{
    // Current terminal inventory at uint64 max is under 1868 bytes with
    // bounded build identifiers; keep one reused buffer, not stacked rows.
    char bytes[2048]{};
    unsigned size{};
    bool overflow{};
    void text(const char* value)
    {
        while (*value && size + 1 < sizeof(bytes))
            bytes[size++] = *value++;
        if (*value)
            overflow = true;
    }
    void number(const char* name, std::uint64_t value)
    {
        text(" ");
        text(name);
        text("=");
        char digits[20];
        unsigned count = 0;
        do
        {
            digits[count++] = static_cast<char>('0' + value % 10);
            value /= 10;
        } while (value);
        while (count && size + 1 < sizeof(bytes))
            bytes[size++] = digits[--count];
        if (count)
            overflow = true;
    }
    void emit()
    {
        text("\n");
        bytes[size] = 0;
        if (overflow)
        {
            h743_write("H743_FORMAT_FAILURE\n");
            h743_finish(91);
            return;
        }
        h743_write(bytes);
    }
};
// Same-task primitive measurements, not producer-to-consumer latency.
// Static samples avoid placing the collection on an RTOS task stack.
std::uint32_t samples[128][4]{};
bool benchmark()
{
    using namespace aether::core;
    message_slot slot;
    channel messages(std::span<message_slot>(&slot, 1));
    endpoint_entry entry;
    endpoint_registry endpoints(
        std::span<endpoint_entry>(&entry, 1),
        {nullptr, [](void*, std::uint64_t, std::uint64_t, endpoint_operation) noexcept
         { return endpoint_status::ok; },
         [](void*, endpoint_handle) noexcept
         {
             return h743_native_notify_roundtrip() == 0 ? endpoint_status::ok
                                                        : endpoint_status::notification_failed;
         }});
    const auto registration = endpoints.register_endpoint(1, 1);
    if (registration.status != endpoint_status::ok)
        return false;
    alignas(4) std::array<std::uint8_t, 32> input{}, output{};
    for (unsigned sample = 0; sample < 128; ++sample)
    {
        for (unsigned byte = 0; byte < input.size(); ++byte)
            input[byte] = static_cast<std::uint8_t>(sample + byte);
        for (unsigned order = 0; order < 4; ++order)
        {
            const unsigned operation = (sample % 2) ? 3 - order : order;
            output.fill(0);
            h743_lock();
            const auto begin = h743_cycles();
            bool okay = false;
            if (operation == 0)
            {
                const auto sent = messages.send(messages.generation(), 77, input);
                const auto received = messages.receive(messages.generation(), output);
                okay = sent == error::ok && received.status == error::ok &&
                       received.size == input.size() && received.contract_id == 77;
            }
            else if (operation == 1)
                okay = h743_native_queue_roundtrip(input.data(), output.data()) == 0;
            else if (operation == 2)
                okay = endpoints.notify(1, registration.handle) == endpoint_status::ok &&
                       endpoints.acknowledge(1, registration.handle) == endpoint_status::ok;
            else
                okay = h743_native_notify_roundtrip() == 0;
            samples[sample][operation] = static_cast<std::uint32_t>(h743_cycles() - begin);
            h743_unlock();
            if (!okay || (operation < 2 && input != output))
                return false;
        }
    }
    if (endpoints.unregister_endpoint(1, registration.handle) != endpoint_status::ok)
        return false;
    for (unsigned sample = 0; sample < 128; ++sample)
    {
        line output_line;
        output_line.text("H743_SAMPLE");
        output_line.number("index", sample);
        output_line.number("channel_cycles", samples[sample][0]);
        output_line.number("native_queue_cycles", samples[sample][1]);
        output_line.number("endpoint_cycles", samples[sample][2]);
        output_line.number("native_notify_cycles", samples[sample][3]);
        output_line.emit();
    }
    return true;
}
void report(const counters& c, bool terminal, std::uint64_t elapsed)
{
    h743_lock();
    const auto observed_client_cycles = client_cycles, observed_server_cycles = server_cycles,
               observed_lock_cycles = lock_cycles;
    const auto observed_maximum_step = maximum_step;
    h743_unlock();
    std::uint32_t cpu_total{}, cpu_idle{};
    h743_cpu_sample_counts(&cpu_total, &cpu_idle);
    const auto cpu_samples = static_cast<std::uint32_t>(cpu_total - cpu_start_total);
    const auto cpu_idle_samples = static_cast<std::uint32_t>(cpu_idle - cpu_start_idle);
    if (cpu_idle_samples > cpu_samples)
    {
        h743_write("H743_CPU_SAMPLE_FAILURE\n");
        h743_finish(95);
        return;
    }
    const auto nonidle_ppm =
        cpu_samples
            ? static_cast<std::uint64_t>(cpu_samples - cpu_idle_samples) * 1000000 / cpu_samples
            : 0;
    line output;
    output.text(terminal ? "H743_TERMINAL" : "H743_CHECKPOINT");
    output.text(" platform=" AETHER_H743_PLATFORM_NAME " revision=" AETHER_H743_REVISION);
    output.number("requested_seconds", AETHER_H743_DURATION_SECONDS);
    output.number("elapsed_ticks", elapsed);
    output.number("tick_hz", h743_tick_hz());
    output.number("cpu_hz", h743_cpu_hz());
    output.number("timer_events", h743_timer_events());
    output.number("cache_state", h743_cache_state());
    output.number("expected_cache_state", AETHER_H743_EXPECTED_CACHE_STATE);
    output.number("irq_events", h743_irq_events());
    output.number("isr_notifications", h743_isr_notifications());
    output.number("cpu_tick_samples", cpu_samples);
    output.number("cpu_idle_tick_samples", cpu_idle_samples);
    output.number("cpu_nonidle_ppm", nonidle_ppm);
    output.number("rounds", c.rounds);
    output.number("submitted", c.submitted);
    output.number("handlers", c.handlers);
    output.number("responded", c.responded);
    output.number("cancelled", c.cancelled);
    output.number("expired", c.expired);
    output.number("late", c.late);
    output.number("request_full", c.request_full);
    output.number("response_full", c.response_full);
    output.number("response_retries", c.response_retries);
    output.number("short_outputs", c.short_outputs);
    output.number("endpoint_registrations", c.endpoint_registrations);
    output.number("endpoint_removals", c.endpoint_removals);
    output.number("stale_endpoints", c.stale_endpoints);
    output.number("coalesced", c.coalesced);
    output.number("native_signals", c.native_signals);
    output.number("publications", c.publications);
    output.number("deliveries", c.deliveries);
    output.number("subscriber_rejections", c.subscriber_rejections);
    output.number("payload_checks", c.payload_checks);
    output.number("resources_registered", c.resources_registered);
    output.number("borrows", c.borrows);
    output.number("lease_releases", c.lease_releases);
    output.number("transfers", c.transfers);
    output.number("retire_denied", c.retire_denied);
    output.number("retired", c.retired);
    output.number("reclaims", c.reclaims);
    output.number("reclaim_retries", c.reclaim_retries);
    output.number("client_steps", c.client_steps);
    output.number("server_steps", c.server_steps);
    output.number("client_cycles", observed_client_cycles);
    output.number("server_cycles", observed_server_cycles);
    output.number("lock_cycles", observed_lock_cycles);
    output.number("max_step_cycles", observed_maximum_step);
    output.number("fault_line", c.fault_line);
    output.number("workload_bytes", sizeof(mixed_workload));
    for (unsigned i = 0; i < 2; ++i)
    {
        output.number(i ? "server_stack_capacity" : "client_stack_capacity",
                      h743_stack_capacity(i));
        output.number(i ? "server_stack_unused" : "client_stack_unused", h743_stack_unused(i));
    }
    output.emit();
    if (terminal)
    {
        // Workers have stopped at a serialized boundary. UART output is outside
        // all measured intervals and outside the reported elapsed workload time.
        const auto timing = workload->timings();
        output = {};
        output.text("H743_METRICS");
        output.number("rpc_count", timing.rpc_count);
        output.number("rpc_cycles", timing.rpc_cycles);
        output.number("rpc_max_cycles", timing.rpc_max_cycles);
        output.number("rpc_max_ticks", timing.rpc_max_ticks);
        output.number("fanout_count", timing.fanout_count);
        output.number("fanout_cycles", timing.fanout_cycles);
        output.number("fanout_max_cycles", timing.fanout_max_cycles);
        output.number("rpc_samples", workload->rpc_samples().size());
        output.number("fanout_samples", workload->fanout_samples().size());
        output.emit();
        const auto histogram = [&](const char* kind, std::span<const std::uint64_t> bins)
        {
            for (unsigned bin = 0; bin < bins.size(); ++bin)
            {
                output = {};
                output.text("H743_HISTOGRAM kind=");
                output.text(kind);
                output.number("bin", bin);
                output.number("count", bins[bin]);
                output.emit();
            }
        };
        histogram("rpc_ticks", workload->rpc_tick_histogram());
        histogram("fanout_both_cycles", workload->fanout_cycle_histogram(false));
        histogram("fanout_partial_cycles", workload->fanout_cycle_histogram(true));
        unsigned index = 0;
        for (const auto& sample : workload->rpc_samples())
        {
            output = {};
            output.text("H743_RPC_SAMPLE");
            output.number("index", index++);
            output.number("request_id", sample.request_id);
            output.number("cycles", sample.cycles);
            output.number("elapsed_ticks", sample.elapsed_ticks);
            output.emit();
        }
        index = 0;
        for (const auto& sample : workload->fanout_samples())
        {
            output = {};
            output.text("H743_FANOUT_SAMPLE");
            output.number("index", index++);
            output.number("cycles", sample.cycles);
            output.number("delivered", sample.delivered);
            output.number("rejected", sample.rejected);
            output.emit();
        }
    }
}
void initialize()
{
    executor = new (executor_bytes) aeolus::executor;
    aeolus::executor_config config{};
    config.max_sources = 3;
    config.max_work_items = 1;
    config.max_timers = 1;
    config.sync = aeolus::baremetal::cortex_m_sync_ops();
    config.clock = {[](void*) noexcept { return h743_ticks() * 1000000ULL; }, nullptr};
    if (executor->init(config, executor_storage) != aeolus::status::ok)
        h743_finish(95);
    const auto recovery_request = executor->post({recovery_work, nullptr, nullptr});
    if (!recovery_request.ok() || executor->poll_one().code != aeolus::status::ok ||
        recovery_callbacks != 1 || recovery.fault_line != 0)
        h743_finish(97);
    line recovery_line;
    recovery_line.text("H743_RECOVERY");
#define RECOVERY_FIELD(name) recovery_line.number(#name, recovery.name)
    RECOVERY_FIELD(accepted);
    RECOVERY_FIELD(replied);
    RECOVERY_FIELD(cancelled);
    RECOVERY_FIELD(expired);
    RECOVERY_FIELD(transport_failed);
    RECOVERY_FIELD(collected);
    RECOVERY_FIELD(duplicate_takes_rejected);
    RECOVERY_FIELD(stale_responses_rejected);
    RECOVERY_FIELD(requests_drained);
    RECOVERY_FIELD(generations);
    RECOVERY_FIELD(fault_line);
#undef RECOVERY_FIELD
    recovery_line.number("executor_callbacks", recovery_callbacks);
    recovery_line.number("cycles", recovery_cycles);
    recovery_line.emit();
    for (unsigned i = 0; i < 2; ++i)
    {
        auto source = executor->register_source(execute_role);
        if (!source.ok())
            h743_finish(95);
        role_sources[i] = source.value();
    }
    auto source = executor->register_source(irq_callback);
    if (!source.ok())
        h743_finish(95);
    irq_source = source.value();
    auto timer = executor->register_timer((h743_ticks() + 1) * 1000000ULL, 1000000ULL,
                                          aeolus::timer_policy::periodic_skip, timer_callback);
    if (!timer.ok())
        h743_finish(95);
    const auto work = executor->post({unused_work, cancelled_work, nullptr});
    if (!work.ok() ||
        executor->post({unused_work, nullptr, nullptr}).error() !=
            aeolus::status::capacity_exhausted ||
        executor->cancel_work(work.value()) != aeolus::status::ok)
        h743_finish(95);
    executor_ready = true;

    workload = new (storage) mixed_workload(
        {nullptr,
         [](void*, role actor) noexcept
         {
             if (executor->notify(role_sources[static_cast<unsigned>(actor)]) != aeolus::status::ok)
                 h743_finish(95);
             h743_notify(0);
         },
         [](void*) noexcept { return h743_cycles(); }});
    if (executor->notify(role_sources[0]) != aeolus::status::ok)
        h743_finish(95);
    start_tick = h743_ticks();
    h743_cpu_sample_counts(&cpu_start_total, &cpu_start_idle);
}
bool advance(role actor)
{
    if (actor == role::server)
        return true;
    const auto lock_start = h743_cycles();
    h743_lock();
    const auto start = h743_cycles();
    lock_cycles += static_cast<std::uint32_t>(start - lock_start);
    if (!workload || stopped)
    {
        h743_unlock();
        return false;
    }
    dispatch_okay = true;
    const bool queued = true;
    const auto result = executor->poll(aeolus::execution_policy::bounded(8, 0));
    const bool okay = queued && result.code == aeolus::status::ok && dispatch_okay;
    const auto elapsed = static_cast<std::uint32_t>(h743_cycles() - start);
    (actor == role::client ? client_cycles : server_cycles) += elapsed;
    if (elapsed > maximum_step)
        maximum_step = elapsed;
    if (!okay)
        stopped = true;
    h743_unlock();
    return okay;
}
void boundary_marker(bool begin, std::uint64_t elapsed = 0)
{
    line marker;
    marker.text(begin ? "H743_START" : "H743_STOP");
    marker.text(" platform=" AETHER_H743_PLATFORM_NAME " revision=" AETHER_H743_REVISION);
    marker.number("requested_seconds", AETHER_H743_DURATION_SECONDS);
    marker.number("tick_hz", h743_tick_hz());
    marker.number(begin ? "start_tick" : "stop_tick", begin ? start_tick : start_tick + elapsed);
    if (!begin)
        marker.number("elapsed_ticks", elapsed);
    marker.emit();
}
void run_client(bool baremetal)
{
    if (h743_cache_state() != AETHER_H743_EXPECTED_CACHE_STATE)
    {
        h743_write("H743_CACHE_FAILURE\n");
        h743_finish(94);
        return;
    }
    if (!benchmark())
    {
        h743_write("H743_BENCHMARK_FAILURE\n");
        h743_finish(92);
        return;
    }
    const auto frequency = h743_tick_hz();
    const auto duration = static_cast<std::uint64_t>(frequency) * AETHER_H743_DURATION_SECONDS;
    if (frequency == 0 || duration == 0 ||
        h743_ticks() > std::numeric_limits<std::uint64_t>::max() - duration)
    {
        h743_write("H743_CLOCK_FAILURE\n");
        h743_finish(93);
        return;
    }
    h743_lock();
    initialize();
    h743_unlock();
    boundary_marker(true);
#ifdef AETHER_H743_CPU_PROFILE
    h743_profile_start();
#endif
    h743_lock();
    announced = true;
    h743_unlock();
    h743_notify(1);
    auto next_report = start_tick + static_cast<std::uint64_t>(h743_tick_hz()) * 10;
    const auto deadline =
        start_tick + static_cast<std::uint64_t>(h743_tick_hz()) * AETHER_H743_DURATION_SECONDS;
    for (;;)
    {
        h743_lock();
        const auto now = h743_ticks();
        if (now >= deadline && workload->boundary())
        {
            const bool passed = workload->finish();
            stopped = true;
            const auto snapshot = workload->snapshot();
            h743_unlock();
#ifdef AETHER_H743_CPU_PROFILE
            h743_profile_stop();
#endif
            boundary_marker(false, now - start_tick);
#ifdef AETHER_H743_CPU_PROFILE
            h743_profile_report();
#endif
            h743_notify(1);
            report(snapshot, true, now - start_tick);
            executor_ready = false;
            line combined;
            combined.text("H743_COMBINED");
            combined.number("irq_callbacks", irq_callbacks);
            combined.number("timer_callbacks", timer_callbacks);
            combined.number("work_cancelled", work_cancelled);
            combined.number("dispatches", dispatches);
            combined.number("reservation_cancels", snapshot.rounds);
            combined.number("buffer_full", snapshot.rounds);
            combined.number("zero_copy_reclaims", snapshot.rounds);
            combined.number("resource_full", snapshot.rounds);
            combined.number("typed_length_rejections", snapshot.rounds);
            combined.number("typed_decodes", snapshot.payload_checks);
            combined.number("typed_encode_bytes", 64 * snapshot.rounds);
            combined.number("typed_decode_bytes", 58 * snapshot.payload_checks);
            combined.emit();
            const auto clean = executor->deinit();
            h743_finish(passed && clean == aeolus::status::ok && irq_callbacks > 0 &&
                                timer_callbacks > 0 && work_cancelled == 1
                            ? 0
                            : 1);
            return;
        }
        const bool failed = stopped;
        const auto snapshot = workload->snapshot();
        h743_unlock();
        if (failed)
        {
            report(snapshot, true, now - start_tick);
            h743_finish(1);
            return;
        }
        if (now >= next_report)
        {
            report(snapshot, false, now - start_tick);
            next_report += static_cast<std::uint64_t>(h743_tick_hz()) * 10;
        }
        if (!advance(role::client))
            continue;
        if (baremetal)
        {
            if (!advance(role::server))
                continue;
        }
        h743_wait(0, 1);
    }
}
} // namespace
extern "C" void aether_h743_baremetal(void)
{
    run_client(true);
}
extern "C" void aether_h743_producer(void)
{
    run_client(true);
}
extern "C" void aether_h743_consumer(void)
{
    for (;;)
    {
        h743_wait(1, 1000);
    }
}
extern "C" void combined_irq_notify()
{
    if (executor_ready)
    {
        const auto status = executor->notify_from_isr(irq_source);
        if (status != aeolus::status::ok)
            h743_finish(96);
    }
}

// SPDX-License-Identifier: MIT
#include "aether/core/channel.hpp"
#include "aether/core/endpoints.hpp"
#include "allocations.hpp"

#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <time.h>
#include <tx_api.h>
namespace
{
using namespace aether::core;
constexpr std::size_t maximum_samples = 4096, payload_size = 32;
constexpr const char* names[]{"native_queue", "aether_channel", "native_semaphore",
                              "aether_endpoint"};
std::size_t sample_count = 500, warmup = 64;
std::uint64_t seed = 1, random_state = 1;
const char* output_directory = nullptr;
TX_THREAD client_thread, server_thread;
TX_MUTEX mutex;
TX_SEMAPHORE server_ready, client_ready;
TX_QUEUE native_requests, native_responses;
alignas(16) unsigned char client_stack[16384], server_stack[16384];
ULONG native_request_storage[payload_size / sizeof(ULONG)],
    native_response_storage[payload_size / sizeof(ULONG)];
message_slot request_slots[1], response_slots[1];
channel requests(request_slots), responses(response_slots);
endpoint_entry endpoint_entries[2];
endpoint_handle server_endpoint, client_endpoint;
std::size_t active_mode{};
std::uint64_t active_sequence{}, returned_sequence{};
struct wake_timestamps
{
    std::uint64_t forward_send{}, forward_wait_return{}, reply_send{}, reply_wait_return{};
};
wake_timestamps active_wakes{}, wake_samples[4][maximum_samples]{};
std::uint64_t forward_samples[4][maximum_samples]{}, reply_samples[4][maximum_samples]{};
std::uint64_t samples[4][maximum_samples]{}, clock_samples[512]{}, sorted[maximum_samples]{};
std::uint64_t sample_sequences[4][maximum_samples]{};
allocation_snapshot mode_allocations[4]{};
std::uint64_t completed[4]{}, callback_signals{};
std::size_t host_stack_sizes[2]{};
int host_policies[2]{}, host_priorities[2]{};
[[noreturn]] void finish(int code)
{
    std::fflush(stdout);
    std::fflush(stderr);
    ::_exit(code);
}
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "ThreadX benchmark failure line=%d\n", line);
        finish(1);
    }
}
#define CHECK(x) check((x), __LINE__)
std::uint64_t stamp()
{
    timespec value{};
    CHECK(::clock_gettime(CLOCK_MONOTONIC_RAW, &value) == 0);
    return static_cast<std::uint64_t>(value.tv_sec) * 1000000000ULL +
           static_cast<std::uint64_t>(value.tv_nsec);
}
std::uint64_t random_number()
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 7;
    random_state ^= random_state << 17;
    return random_state;
}
int tracer_pid()
{
    auto* status = std::fopen("/proc/thread-self/status", "r");
    CHECK(status);
    char line[256]{};
    int tracer = -1;
    while (std::fgets(line, sizeof(line), status))
        if (std::sscanf(line, "TracerPid: %d", &tracer) == 1)
            break;
    CHECK(std::fclose(status) == 0);
    CHECK(tracer == 0); // Fail closed for tracing or unavailable tracer status.
    return tracer;
}
int main_tracer_before = -1;
int task_tracer_before[2]{-1, -1}, task_tracer_after[2]{-1, -1};
int host_nice[2]{};
void task_environment(std::size_t index)
{
    task_tracer_before[index] = tracer_pid();
    errno = 0;
    host_nice[index] = ::getpriority(PRIO_PROCESS, 0);
    CHECK(errno == 0);
    pthread_attr_t attributes;
    CHECK(::pthread_getattr_np(::pthread_self(), &attributes) == 0);
    void* address = nullptr;
    CHECK(::pthread_attr_getstack(&attributes, &address, &host_stack_sizes[index]) == 0 && address);
    CHECK(::pthread_attr_destroy(&attributes) == 0);
    sched_param schedule{};
    CHECK(::pthread_getschedparam(::pthread_self(), &host_policies[index], &schedule) == 0);
    host_priorities[index] = schedule.sched_priority;
}
struct lock
{
    lock()
    {
        CHECK(tx_mutex_get(&mutex, TX_WAIT_FOREVER) == TX_SUCCESS);
    }
    ~lock()
    {
        CHECK(tx_mutex_put(&mutex) == TX_SUCCESS);
    }
};
endpoint_status authorize(void*, std::uint64_t caller, std::uint64_t owner,
                          endpoint_operation) noexcept
{
    return caller == 1 && owner == 1 ? endpoint_status::ok : endpoint_status::permission_denied;
}
endpoint_status signal_endpoint(void*, endpoint_handle handle) noexcept
{
    ++callback_signals;
    return tx_semaphore_put(handle.index == server_endpoint.index ? &server_ready
                                                                  : &client_ready) == TX_SUCCESS
               ? endpoint_status::ok
               : endpoint_status::notification_failed;
}
endpoint_registry endpoints(endpoint_entries, {nullptr, authorize, signal_endpoint});
void wake(bool server)
{
    if (active_mode == 3)
        CHECK(endpoints.notify(1, server ? server_endpoint : client_endpoint) ==
              endpoint_status::ok);
    else
        CHECK(tx_semaphore_put(server ? &server_ready : &client_ready) == TX_SUCCESS);
}
void acknowledge(bool server)
{
    if (active_mode == 3)
        CHECK(endpoints.acknowledge(1, server ? server_endpoint : client_endpoint) ==
              endpoint_status::ok);
}
std::array<ULONG, payload_size / sizeof(ULONG)> payload(std::uint64_t sequence)
{
    std::array<ULONG, payload_size / sizeof(ULONG)> result{};
    auto* bytes = reinterpret_cast<unsigned char*>(result.data());
    for (std::size_t i = 0; i < payload_size; ++i)
        bytes[i] = static_cast<unsigned char>((sequence * 29 + seed + i * 13) & 255U);
    return result;
}
void server_task(ULONG)
{
    task_environment(1);
    const auto iterations = 4 * (warmup + sample_count);
    for (std::size_t iteration = 0; iteration < iterations; ++iteration)
    {
        CHECK(tx_semaphore_get(&server_ready, 500) == TX_SUCCESS);
        const auto wait_return = stamp(); // Identical receiver boundary for both readiness paths.
        lock guard;
        active_wakes.forward_wait_return = wait_return;
        acknowledge(true);
        const auto expected = payload(active_sequence);
        std::array<ULONG, payload_size / sizeof(ULONG)> bytes{};
        if (active_mode == 0)
        {
            CHECK(tx_queue_receive(&native_requests, bytes.data(), TX_NO_WAIT) == TX_SUCCESS);
            CHECK(bytes == expected);
            CHECK(tx_queue_send(&native_responses, bytes.data(), TX_NO_WAIT) == TX_SUCCESS);
        }
        else if (active_mode == 1)
        {
            const auto received =
                requests.receive(1, {reinterpret_cast<std::uint8_t*>(bytes.data()), payload_size});
            CHECK(received.status == error::ok && received.size == payload_size &&
                  received.contract_id == 7 && bytes == expected);
            CHECK(responses.send(
                      1, 7, {reinterpret_cast<const std::uint8_t*>(bytes.data()), payload_size}) ==
                  error::ok);
        }
        returned_sequence = active_sequence;
        ++completed[active_mode];
        active_wakes.reply_send = stamp();
        wake(false);
    }
    task_tracer_after[1] = tracer_pid();
}
void statistics(FILE* file, const char* name, const std::uint64_t* data, std::size_t count,
                bool comma)
{
    std::copy(data, data + count, sorted);
    std::sort(sorted, sorted + count);
    const auto quantile = [count](std::size_t percent) { return (count * percent + 99) / 100 - 1; };
    std::fprintf(file,
                 "%s\"%s\":{\"samples\":%zu,\"p50_ns\":%llu,\"p95_ns\":%llu,\"p99_ns\":%llu,\"max_"
                 "ns\":%llu}",
                 comma ? "," : "", name, count,
                 static_cast<unsigned long long>(sorted[quantile(50)]),
                 static_cast<unsigned long long>(sorted[quantile(95)]),
                 static_cast<unsigned long long>(sorted[quantile(99)]),
                 static_cast<unsigned long long>(sorted[count - 1]));
}
FILE* open_output(const char* name)
{
    char path[4096]{};
    const auto size = std::snprintf(path, sizeof(path), "%s/%s", output_directory, name);
    CHECK(size > 0 && static_cast<std::size_t>(size) < sizeof(path));
    auto* file = std::fopen(path, "w");
    CHECK(file);
    return file;
}
void report()
{
    auto* raw = open_output("samples.csv");
    std::fputs("mode,sample,round_trip_ns,execution_sequence,forward_send_ns,forward_wait_return_"
               "ns,reply_send_ns,reply_wait_return_ns,forward_ns,reply_ns\n",
               raw);
    for (std::size_t mode = 0; mode < 4; ++mode)
        for (std::size_t sample = 0; sample < sample_count; ++sample)
            std::fprintf(
                raw, "%s,%zu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n", names[mode], sample,
                static_cast<unsigned long long>(samples[mode][sample]),
                static_cast<unsigned long long>(sample_sequences[mode][sample]),
                static_cast<unsigned long long>(wake_samples[mode][sample].forward_send),
                static_cast<unsigned long long>(wake_samples[mode][sample].forward_wait_return),
                static_cast<unsigned long long>(wake_samples[mode][sample].reply_send),
                static_cast<unsigned long long>(wake_samples[mode][sample].reply_wait_return),
                static_cast<unsigned long long>(forward_samples[mode][sample]),
                static_cast<unsigned long long>(reply_samples[mode][sample]));
    for (std::size_t sample = 0; sample < 512; ++sample)
        std::fprintf(raw, "clock_pair,%zu,%llu,0,0,0,0,0,0,0\n", sample,
                     static_cast<unsigned long long>(clock_samples[sample]));
    CHECK(std::fclose(raw) == 0);
    auto* summary = open_output("summary.json");
    std::fprintf(summary,
                 "{\"schema\":1,\"passed\":true,\"simulator\":\"ThreadX Linux "
                 "GNU\",\"seed\":%llu,\"warmup_per_mode\":%zu,\"outstanding\":1,\"queue_payload_"
                 "bytes\":%zu,\"distributions\":{",
                 static_cast<unsigned long long>(seed), warmup, payload_size);
    for (std::size_t mode = 0; mode < 4; ++mode)
        statistics(summary, names[mode], samples[mode], sample_count, mode != 0);
    statistics(summary, "clock_pair", clock_samples, 512, true);
    std::fputs("},\"one_way_readiness\":{", summary);
    for (std::size_t mode = 2; mode < 4; ++mode)
    {
        std::fprintf(summary, "%s\"%s\":{\"forward\":{", mode == 2 ? "" : ",", names[mode]);
        statistics(summary, "wait_return", forward_samples[mode], sample_count, false);
        std::fputs("},\"reply\":{", summary);
        statistics(summary, "wait_return", reply_samples[mode], sample_count, false);
        std::fputs("}}", summary);
    }
    std::fputs("},\"linked_allocation_observations\":[", summary);
    for (std::size_t mode = 0; mode < 4; ++mode)
        std::fprintf(summary,
                     "%s{\"mode\":\"%s\",\"calls\":%llu,\"frees\":%llu,\"requested_bytes\":%llu}",
                     mode ? "," : "", names[mode],
                     static_cast<unsigned long long>(mode_allocations[mode].calls),
                     static_cast<unsigned long long>(mode_allocations[mode].frees),
                     static_cast<unsigned long long>(mode_allocations[mode].requested_bytes));
    rusage usage{};
    CHECK(::getrusage(RUSAGE_SELF, &usage) == 0);
    std::fprintf(
        summary,
        "],\"footprint\":{\"aether_two_channels_and_slots_bytes\":%zu,\"native_two_queues_"
        "and_storage_bytes\":%zu,\"aether_registry_and_two_entries_bytes\":%zu,\"shared_"
        "native_semaphores_mutex_bytes\":%zu,\"threadx_two_thread_objects_bytes\":%zu,"
        "\"provided_fake_stack_bytes\":%zu,\"host_client_stack_reserved_bytes\":%zu,"
        "\"host_server_stack_reserved_bytes\":%zu,\"sample_storage_bytes\":%zu,\"peak_"
        "process_rss_kib\":%ld,\"stack_high_water_supported\":false},\"host_client_"
        "policy\":%d,\"host_server_policy\":%d,\"host_client_priority\":%d,\"host_server_"
        "priority\":%d,\"host_client_nice\":%d,\"host_server_nice\":%d,\"endpoint_callbacks\":%llu,"
        "\"physical_mcu_timing\":false,\"tracer_pid\":{\"main_before\":%d,\"tasks_before\":[%d,%d],"
        "\"tasks_after\":[%d,%d]}}\n",
        sizeof(requests) + sizeof(responses) + sizeof(request_slots) + sizeof(response_slots),
        sizeof(native_requests) + sizeof(native_responses) + sizeof(native_request_storage) +
            sizeof(native_response_storage),
        sizeof(endpoints) + sizeof(endpoint_entries),
        sizeof(server_ready) + sizeof(client_ready) + sizeof(mutex),
        sizeof(client_thread) + sizeof(server_thread), sizeof(client_stack) + sizeof(server_stack),
        host_stack_sizes[0], host_stack_sizes[1],
        sizeof(samples) + sizeof(clock_samples) + sizeof(sorted) + sizeof(sample_sequences) +
            sizeof(wake_samples) + sizeof(forward_samples) + sizeof(reply_samples),
        usage.ru_maxrss, host_policies[0], host_policies[1], host_priorities[0], host_priorities[1],
        host_nice[0], host_nice[1], static_cast<unsigned long long>(callback_signals),
        main_tracer_before, task_tracer_before[0], task_tracer_before[1], task_tracer_after[0],
        task_tracer_after[1]);
    CHECK(std::fclose(summary) == 0);
}
void client_task(ULONG)
{
    task_environment(0);
    const auto first = endpoints.register_endpoint(1, 1),
               second = endpoints.register_endpoint(1, 1);
    CHECK(first.status == endpoint_status::ok && second.status == endpoint_status::ok);
    server_endpoint = first.handle;
    client_endpoint = second.handle;
    for (auto& sample : clock_samples)
    {
        const auto start = stamp();
        sample = stamp() - start;
    }
    std::uint64_t sequence = 0;
    for (std::size_t round = 0; round < warmup + sample_count; ++round)
    {
        std::array<std::size_t, 4> order{0, 1, 2, 3};
        for (std::size_t i = 3; i > 0; --i)
            std::swap(order[i], order[random_number() % (i + 1)]);
        for (const auto mode : order)
        {
            auto bytes = payload(++sequence);
            const auto allocation_start = allocations();
            const auto start = stamp();
            {
                lock guard;
                active_mode = mode;
                active_sequence = sequence;
                if (mode == 0)
                    CHECK(tx_queue_send(&native_requests, bytes.data(), TX_NO_WAIT) == TX_SUCCESS);
                else if (mode == 1)
                    CHECK(requests.send(1, 7,
                                        {reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                         payload_size}) == error::ok);
                active_wakes.forward_send = stamp();
                wake(true);
            }
            CHECK(tx_semaphore_get(&client_ready, 500) == TX_SUCCESS);
            const auto wait_return = stamp();
            {
                lock guard;
                active_wakes.reply_wait_return = wait_return;
                acknowledge(false);
                CHECK(returned_sequence == sequence);
                if (mode == 0)
                {
                    std::array<ULONG, payload_size / sizeof(ULONG)> received{};
                    CHECK(tx_queue_receive(&native_responses, received.data(), TX_NO_WAIT) ==
                              TX_SUCCESS &&
                          received == bytes);
                }
                else if (mode == 1)
                {
                    std::array<ULONG, payload_size / sizeof(ULONG)> received{};
                    const auto message = responses.receive(
                        1, {reinterpret_cast<std::uint8_t*>(received.data()), payload_size});
                    CHECK(message.status == error::ok && message.size == payload_size &&
                          message.contract_id == 7 && received == bytes);
                }
            }
            const auto elapsed = stamp() - start;
            const auto allocation_end = allocations();
            if (round >= warmup)
            {
                samples[mode][round - warmup] = elapsed;
                sample_sequences[mode][round - warmup] = sequence;
                CHECK(active_wakes.forward_send <= active_wakes.forward_wait_return &&
                      active_wakes.forward_wait_return <= active_wakes.reply_send &&
                      active_wakes.reply_send <= active_wakes.reply_wait_return);
                wake_samples[mode][round - warmup] = active_wakes;
                forward_samples[mode][round - warmup] =
                    active_wakes.forward_wait_return - active_wakes.forward_send;
                reply_samples[mode][round - warmup] =
                    active_wakes.reply_wait_return - active_wakes.reply_send;
                mode_allocations[mode].calls += allocation_end.calls - allocation_start.calls;
                mode_allocations[mode].frees += allocation_end.frees - allocation_start.frees;
                mode_allocations[mode].requested_bytes +=
                    allocation_end.requested_bytes - allocation_start.requested_bytes;
            }
        }
        // Matched pacing outside every timed interval; yields to other host work.
        CHECK(tx_thread_sleep(1) == TX_SUCCESS);
    }
    task_tracer_after[0] = tracer_pid();
    for (const auto count : completed)
        CHECK(count == warmup + sample_count);
    CHECK(callback_signals == 2 * (warmup + sample_count));
    CHECK(tx_semaphore_get(&server_ready, TX_NO_WAIT) == TX_NO_INSTANCE);
    CHECK(tx_semaphore_get(&client_ready, TX_NO_WAIT) == TX_NO_INSTANCE);
    CHECK(requests.pending() == 0 && responses.pending() == 0);
    UINT state = 0;
    const auto deadline = tx_time_get() + 100;
    do
    {
        CHECK(tx_thread_info_get(&server_thread, nullptr, &state, nullptr, nullptr, nullptr,
                                 nullptr, nullptr, nullptr) == TX_SUCCESS);
        if (state != TX_COMPLETED)
        {
            CHECK(tx_time_get() < deadline);
            CHECK(tx_thread_sleep(1) == TX_SUCCESS);
        }
    } while (state != TX_COMPLETED);
    // Never cancel an active task through C++ noexcept frames.
    CHECK(tx_thread_terminate(&server_thread) == TX_SUCCESS);
    CHECK(tx_thread_delete(&server_thread) == TX_SUCCESS);
    report();
    std::puts("AETHER THREADX BENCHMARK PASS");
    finish(0);
}
} // namespace
extern "C" void tx_application_define(void*)
{
    static char mutex_name[] = "common-lock", server_signal[] = "server-ready",
                client_signal[] = "client-ready";
    static char request_name[] = "native-request", response_name[] = "native-response",
                client_name[] = "client", server_name[] = "server";
    CHECK(tx_mutex_create(&mutex, mutex_name, TX_INHERIT) == TX_SUCCESS);
    CHECK(tx_semaphore_create(&server_ready, server_signal, 0) == TX_SUCCESS);
    CHECK(tx_semaphore_create(&client_ready, client_signal, 0) == TX_SUCCESS);
    CHECK(tx_queue_create(&native_requests, request_name, payload_size / sizeof(ULONG),
                          native_request_storage, sizeof(native_request_storage)) == TX_SUCCESS);
    CHECK(tx_queue_create(&native_responses, response_name, payload_size / sizeof(ULONG),
                          native_response_storage, sizeof(native_response_storage)) == TX_SUCCESS);
    CHECK(tx_thread_create(&client_thread, client_name, client_task, 0, client_stack,
                           sizeof(client_stack), 4, 4, TX_NO_TIME_SLICE,
                           TX_AUTO_START) == TX_SUCCESS);
    CHECK(tx_thread_create(&server_thread, server_name, server_task, 0, server_stack,
                           sizeof(server_stack), 8, 8, TX_NO_TIME_SLICE,
                           TX_AUTO_START) == TX_SUCCESS);
}
int main(int argc, char** argv)
{
    CHECK(argc == 4 || argc == 5);
    if (argc == 5)
    {
        const auto parsed_warmup = std::from_chars(argv[4], argv[4] + std::strlen(argv[4]), warmup);
        CHECK(parsed_warmup.ec == std::errc{} &&
              parsed_warmup.ptr == argv[4] + std::strlen(argv[4]) && warmup <= 64);
    }
    const auto parsed = std::from_chars(argv[1], argv[1] + std::strlen(argv[1]), sample_count);
    CHECK(parsed.ec == std::errc{} && parsed.ptr == argv[1] + std::strlen(argv[1]) &&
          sample_count >= 16 && sample_count <= maximum_samples);
    const auto seed_parsed = std::from_chars(argv[2], argv[2] + std::strlen(argv[2]), seed);
    CHECK(seed_parsed.ec == std::errc{} && seed_parsed.ptr == argv[2] + std::strlen(argv[2]) &&
          seed != 0);
    random_state = seed;
    output_directory = argv[3];
    errno = 0;
    CHECK(::nice(10) != -1 || errno == 0);
    main_tracer_before = tracer_pid();
    tx_kernel_enter();
    return 40;
}

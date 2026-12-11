// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"
#include "aether/transports/linux_ipc.hpp"
#include "aether/transports/shared_publication.hpp"
#include "aether/transports/shared_sender.hpp"

#include <poll.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <malloc.h>
#include <signal.h>
#include <stdexcept>
#include <string>

namespace
{
using namespace aether::core;
using namespace aether::transports;
using clock_type = std::chrono::steady_clock;
constexpr std::uint32_t capacity = 16;
constexpr std::uint64_t timeout_ns = 5000000000ULL;
struct totals
{
    std::uint64_t operations{}, sent{}, received{}, responded{}, cancelled{}, expired{}, late{},
        full_rejections{};
    std::uint64_t killed{}, normal{}, reaped{}, reclaimed{}, stale{}, failures{};
    std::uint64_t rss_initial{}, rss_final{}, rss_min{}, rss_max{}, child_max_rss{};
    std::size_t fd_initial{}, fd_final{};
    std::uint64_t resources_registered{}, resources_reclaimed{}, leases_created{},
        queued_released{}, held_retired{}, live_released{}, retirement_denied{}, reclaim_retries{};
    std::size_t allocated_initial{}, allocated_final{}, allocated_min{}, allocated_max{};
};
struct options
{
    std::string mode{"shared"}, report;
    std::uint64_t seconds{10}, seed{1}, operations{}, pace_us{1000};
    bool explicit_pace{false};
};
void check(bool value, int line)
{
    if (!value)
    {
        throw std::runtime_error("assertion line " + std::to_string(line));
    }
}
#define CHECK(value) check((value), __LINE__)
std::uint64_t now()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(clock_type::now().time_since_epoch())
            .count());
}
void pause_us(std::uint64_t microseconds)
{
    timespec delay{static_cast<time_t>(microseconds / 1000000),
                   static_cast<long>((microseconds % 1000000) * 1000)};
    while (::nanosleep(&delay, &delay) != 0)
    {
        CHECK(errno == EINTR);
    }
}
void tick(std::uint64_t deadline)
{
    CHECK(now() < deadline);
    pause_us(50);
}
std::size_t fd_count()
{
    auto* directory = ::opendir("/proc/self/fd");
    CHECK(directory != nullptr);
    std::size_t count = 0;
    while (const auto* entry = ::readdir(directory))
    {
        if (entry->d_name[0] != '.')
        {
            ++count;
        }
    }
    CHECK(::closedir(directory) == 0);
    return count;
}
std::uint64_t rss()
{
    auto* file = std::fopen("/proc/self/statm", "r");
    CHECK(file != nullptr);
    unsigned long total = 0, resident = 0;
    const auto scanned = std::fscanf(file, "%lu %lu", &total, &resident);
    CHECK(std::fclose(file) == 0 && scanned == 2);
    const auto page = ::sysconf(_SC_PAGESIZE);
    CHECK(page > 0);
    return resident * static_cast<std::uint64_t>(page) / 1024;
}
void sample(totals& counts)
{
    counts.allocated_final = ::mallinfo2().uordblks;
    if (counts.allocated_final < counts.allocated_min)
    {
        counts.allocated_min = counts.allocated_final;
    }
    if (counts.allocated_final > counts.allocated_max)
    {
        counts.allocated_max = counts.allocated_final;
    }
    counts.rss_final = rss();
    if (counts.rss_final < counts.rss_min)
    {
        counts.rss_min = counts.rss_final;
    }
    if (counts.rss_final > counts.rss_max)
    {
        counts.rss_max = counts.rss_final;
    }
}
struct child_guard
{
    pid_t pid{-1};
    ~child_guard()
    {
        if (pid > 0)
        {
            (void)::kill(pid, SIGKILL);
            while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR)
            {
            }
        }
    }
    void reap(bool killed, totals& counts)
    {
        const auto deadline = now() + timeout_ns;
        int status = 0;
        rusage usage{};
        for (;;)
        {
            const auto result = ::wait4(pid, &status, WNOHANG, &usage);
            if (result == pid)
            {
                break;
            }
            CHECK(result == 0 || (result < 0 && errno == EINTR));
            tick(deadline);
        }
        pid = -1;
        CHECK(killed ? WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL
                     : WIFEXITED(status) && WEXITSTATUS(status) == 0);
        ++counts.reaped;
        const auto peak = static_cast<std::uint64_t>(usage.ru_maxrss);
        if (peak > counts.child_max_rss)
        {
            counts.child_max_rss = peak;
        }
    }
};
std::array<std::uint8_t, 8> payload(std::uint64_t seed, std::uint64_t sequence)
{
    std::array<std::uint8_t, 8> bytes{};
    auto value = seed ^ (sequence * 0x9e3779b97f4a7c15ULL);
    value ^= value >> 30;
    value *= 0xbf58476d1ce4e5b9ULL;
    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        bytes[i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
    return bytes;
}
struct mapped_regions
{
    int fd{-1};
    std::byte* memory{};
    std::size_t size{}, stride{}, bytes{};
    mapped_regions()
    {
        const auto required = shared_region_size(capacity);
        CHECK(required.status == shared_status::ok);
        bytes = required.bytes;
        const auto page = ::sysconf(_SC_PAGESIZE);
        CHECK(page > 0);
        const auto alignment = static_cast<std::size_t>(page);
        stride = ((bytes + alignment - 1) / alignment) * alignment;
        size = stride * 2;
        char path[] = "/tmp/aether-campaign-XXXXXX";
        fd = ::mkstemp(path);
        CHECK(fd >= 0);
        CHECK(::unlink(path) == 0);
        CHECK(::ftruncate(fd, static_cast<off_t>(size)) == 0);
        memory = static_cast<std::byte*>(
            ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
        CHECK(memory != MAP_FAILED);
        CHECK(initialize_shared_region({memory, bytes}, capacity, 17) == shared_status::ok);
        CHECK(initialize_shared_region({memory + stride, bytes}, capacity, 29) ==
              shared_status::ok);
    }
    void remap_child()
    {
        auto* alternate = static_cast<std::byte*>(
            ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
        CHECK(alternate != MAP_FAILED && alternate != memory);
        CHECK(::munmap(memory, size) == 0);
        memory = alternate;
    }
    ~mapped_regions()
    {
        if (memory && memory != MAP_FAILED)
        {
            (void)::munmap(memory, size);
        }
        if (fd >= 0)
        {
            (void)::close(fd);
        }
    }
};
void child_lifetime(pid_t parent)
{
    CHECK(::prctl(PR_SET_PDEATHSIG, SIGKILL) == 0);
    CHECK(::getppid() == parent);
}
void shared_server(mapped_regions& region, const options& configuration)
{
    region.remap_child();
    shared_channel input, output;
    CHECK(input.attach({region.memory, region.bytes}, 17) == shared_status::ok);
    CHECK(output.attach({region.memory + region.stride, region.bytes}, 29) == shared_status::ok);
    std::uint64_t batch = 0;
    for (;;)
    {
        const auto deadline = now() + timeout_ns;
        request_key keys[capacity]{};
        for (std::uint32_t i = 0; i < capacity;)
        {
            std::uint8_t bytes[64]{};
            const auto message = input.receive(bytes);
            if (message.status == shared_status::closed)
            {
                CHECK(i == 0);
                CHECK(output.shutdown() == shared_status::ok);
                return;
            }
            if (message.status == shared_status::empty)
            {
                tick(deadline);
                continue;
            }
            CHECK(message.status == shared_status::ok && message.contract_id == i + 1);
            const auto expected = payload(configuration.seed, batch * capacity + i);
            if (configuration.mode == "rpc")
            {
                const auto request = decode_request({bytes, message.size});
                CHECK(request.status == rpc_status::ok &&
                      request.payload.size() == expected.size());
                CHECK(request.key.generation == 17 && request.key.id == batch * capacity + i + 1);
                CHECK(std::memcmp(request.payload.data(), expected.data(), expected.size()) == 0);
                keys[i] = request.key;
            }
            else
            {
                CHECK(message.size == expected.size() &&
                      std::memcmp(bytes, expected.data(), expected.size()) == 0);
            }
            ++i;
        }
        for (std::uint32_t remaining = capacity; remaining != 0;)
        {
            const auto i = remaining - 1;
            const auto bytes = payload(configuration.seed, batch * capacity + i);
            if (configuration.mode == "rpc")
            {
                const auto status =
                    send_response(as_sender(output), 29, i + 1, keys[i], i + 100, bytes);
                if (status == error::full)
                {
                    tick(deadline);
                    continue;
                }
                CHECK(status == error::ok);
            }
            else
            {
                const auto status = output.send(i + 1, bytes);
                if (status == shared_status::full)
                {
                    tick(deadline);
                    continue;
                }
                CHECK(status == shared_status::ok);
            }
            --remaining;
        }
        ++batch;
    }
}
bool running(const options& configuration, const totals& counts, std::uint64_t end)
{
    return now() < end &&
           (configuration.operations == 0 || counts.operations < configuration.operations);
}
void shared_campaign(const options& configuration, totals& counts, std::uint64_t end)
{
    mapped_regions regions;
    child_guard child;
    const auto parent_pid = ::getpid();
    child.pid = ::fork();
    CHECK(child.pid >= 0);
    if (child.pid == 0)
    {
        try
        {
            child_lifetime(parent_pid);
            shared_server(regions, configuration);
            ::_exit(0);
        }
        catch (const std::exception& failure)
        {
            std::fprintf(stderr, "child: %s\n", failure.what());
            ::_exit(1);
        }
    }
    shared_channel output, input;
    CHECK(output.attach({regions.memory, regions.bytes}, 17) == shared_status::ok);
    CHECK(input.attach({regions.memory + regions.stride, regions.bytes}, 29) == shared_status::ok);
    pending_request slots[capacity];
    rpc_tracker tracker(as_sender(output), slots);
    while (running(configuration, counts, end))
    {
        const auto deadline = now() + timeout_ns;
        const auto batch = counts.operations;
        request_key keys[capacity]{};
        for (std::uint32_t i = 0; i < capacity; ++i)
        {
            const auto bytes = payload(configuration.seed, batch * capacity + i);
            if (configuration.mode == "rpc")
            {
                const auto request = tracker.submit(i + 1, bytes, {i == 2 || i == 3, batch + 1});
                CHECK(request.status == rpc_status::ok);
                keys[i] = request.key;
            }
            else
            {
                CHECK(output.send(i + 1, bytes) == shared_status::ok);
            }
            ++counts.sent;
        }
        if (configuration.mode == "rpc")
        {
            CHECK(tracker.submit(1, {}).status == rpc_status::full);
            ++counts.full_rejections;
            CHECK(tracker.cancel(keys[0]) == rpc_status::ok);
            CHECK(tracker.cancel(keys[1]) == rpc_status::ok);
            CHECK(tracker.expire(batch + 1) == rpc_status::ok);
        }
        for (std::uint32_t remaining = capacity; remaining != 0;)
        {
            std::uint8_t bytes[64]{};
            const auto message = input.receive(bytes);
            if (message.status == shared_status::empty)
            {
                tick(deadline);
                continue;
            }
            const auto i = remaining - 1;
            CHECK(message.status == shared_status::ok && message.contract_id == i + 1);
            if (configuration.mode == "rpc")
            {
                const auto status =
                    tracker.accept_response(message.contract_id, {bytes, message.size});
                CHECK(status == (i < 4 ? rpc_status::late_response : rpc_status::ok));
                if (i < 4)
                {
                    ++counts.late;
                }
            }
            else
            {
                const auto expected = payload(configuration.seed, batch * capacity + i);
                CHECK(message.size == expected.size() &&
                      std::memcmp(bytes, expected.data(), expected.size()) == 0);
            }
            ++counts.received;
            --remaining;
        }
        if (configuration.mode == "rpc")
        {
            for (std::uint32_t i = 0; i < capacity; ++i)
            {
                std::uint8_t bytes[8]{};
                const auto completion = tracker.take(keys[i], bytes);
                CHECK(completion.status == rpc_status::ok);
                if (i < 2)
                {
                    CHECK(completion.state == rpc_state::cancelled && completion.size == 0);
                    ++counts.cancelled;
                }
                else if (i < 4)
                {
                    CHECK(completion.state == rpc_state::timed_out && completion.size == 0);
                    ++counts.expired;
                }
                else
                {
                    const auto expected = payload(configuration.seed, batch * capacity + i);
                    CHECK(completion.state == rpc_state::responded &&
                          completion.remote_status == i + 100);
                    CHECK(completion.size == expected.size() &&
                          std::memcmp(bytes, expected.data(), expected.size()) == 0);
                    ++counts.responded;
                }
                CHECK(tracker.poll(keys[i]).status == rpc_status::unknown_request);
            }
        }
        ++counts.operations;
        sample(counts);
        pause_us(configuration.pace_us);
    }
    tracker.shutdown();
    CHECK(tracker.submit(1, {}).status == rpc_status::stopped);
    CHECK(output.shutdown() == shared_status::ok);
    const auto deadline = now() + timeout_ns;
    while (input.receive({}).status != shared_status::closed)
    {
        tick(deadline);
    }
    child.reap(false, counts);
    ++counts.normal;
    CHECK(counts.sent == counts.received && counts.sent == counts.operations * capacity);
    if (configuration.mode == "rpc")
    {
        CHECK(counts.sent == counts.responded + counts.cancelled + counts.expired);
        CHECK(counts.late == counts.cancelled + counts.expired);
        CHECK(counts.full_rejections == counts.operations);
    }
}
void progress(ipc_connection& connection, std::uint64_t deadline)
{
    const auto status = connection.progress(now());
    CHECK(status == ipc_status::pending || status == ipc_status::ok);
    tick(deadline);
}
struct recovery_platform
{
    totals* counts{};
    bool quiescent{};
    bool fail_reclaim{};
};
ownership_status authorize_recovery(void* context, std::uint64_t caller, std::uint64_t owner,
                                    std::uint64_t borrower, buffer_descriptor,
                                    ownership_operation operation) noexcept
{
    const auto& state = *static_cast<recovery_platform*>(context);
    if (operation == ownership_operation::retire_borrower)
    {
        return caller == 99 && borrower == 2 && state.quiescent
                   ? ownership_status::ok
                   : ownership_status::permission_denied;
    }
    return caller == owner ||
                   (operation == ownership_operation::release_lease && caller == borrower)
               ? ownership_status::ok
               : ownership_status::permission_denied;
}
ownership_status reclaim_resource(void* context, buffer_descriptor) noexcept
{
    auto& state = *static_cast<recovery_platform*>(context);
    if (state.fail_reclaim)
    {
        return ownership_status::reclaim_failed;
    }
    ++state.counts->resources_reclaimed;
    return ownership_status::ok;
}
struct data_mapping
{
    std::uint8_t* bytes{static_cast<std::uint8_t*>(
        ::mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0))};
    data_mapping()
    {
        CHECK(bytes != MAP_FAILED);
    }
    ~data_mapping()
    {
        (void)::munmap(bytes, 4096);
    }
};
void lifecycle_campaign(const options& configuration, totals& counts, std::uint64_t end)
{
    ipc_listener listener;
    ipc_connection server;
    data_mapping shared_data;
    mapped_regions descriptor_regions;
    shared_channel descriptor_queue;
    CHECK(descriptor_queue.attach({descriptor_regions.memory, descriptor_regions.bytes}, 17) ==
          shared_status::ok);
    resource_entry resources[1];
    lease_entry leases[3];
    recovery_platform platform{&counts};
    ownership_ledger ledger(resources, leases, {&platform, authorize_recovery, reclaim_resource});
    subscription_entry subscriptions[1];
    publisher publications(ledger, subscriptions);
    std::uint64_t last_resource_generation = 0;
    char name[100]{};
    std::snprintf(name, sizeof(name), "aether-campaign-%d", ::getpid());
    CHECK(listener.open(name) == ipc_status::ok);
    const auto baseline = fd_count();
    message_sender previous{};
    std::uint64_t previous_generation = 0;
    while (running(configuration, counts, end))
    {
        const auto generation = counts.operations + 1;
        const bool terminate_peer = counts.operations % 2 != 0;
        const auto expected = payload(configuration.seed, generation);
        std::memcpy(shared_data.bytes, expected.data(), expected.size());
        platform.quiescent = false;
        platform.fail_reclaim = false;
        const auto resource = ledger.register_resource(1, 1, 4096);
        CHECK(resource.status == ownership_status::ok);
        CHECK(resource.descriptor.generation > last_resource_generation);
        last_resource_generation = resource.descriptor.generation;
        ++counts.resources_registered;
        const auto live = ledger.borrow(1, 3, resource.descriptor);
        CHECK(live.status == ownership_status::ok);
        const auto subscription =
            publications.subscribe(77, 2, as_publication_queue(descriptor_queue));
        CHECK(subscription.status == publication_status::ok);
        subscriber_delivery delivery[1];
        CHECK(publications.publish(1, 77, resource.descriptor, delivery).delivered == 1);
        CHECK(publications.publish(1, 77, resource.descriptor, delivery).delivered == 1);
        counts.leases_created += 3;
        CHECK(ledger.counts().leases == 3);
        child_guard child;
        const auto parent_pid = ::getpid();
        child.pid = ::fork();
        CHECK(child.pid >= 0);
        if (child.pid == 0)
        {
            listener.close();
            try
            {
                child_lifetime(parent_pid);
                ipc_connection connection;
                const auto deadline = now() + timeout_ns;
                CHECK(connection.start_connect(name, capacity, {}, deadline) ==
                      ipc_status::pending);
                while (connection.state() != ipc_state::ready)
                {
                    progress(connection, deadline);
                }
                CHECK(connection.generation() == generation);
                std::uint8_t descriptor_bytes[k_publication_descriptor_size]{};
                const auto descriptor_message = descriptor_queue.receive(descriptor_bytes);
                CHECK(descriptor_message.status == shared_status::ok &&
                      descriptor_message.contract_id == 77);
                const auto held = decode_publication(descriptor_bytes);
                CHECK(held.status == publication_status::ok);
                CHECK(held.descriptor.index == resource.descriptor.index &&
                      held.descriptor.generation == resource.descriptor.generation &&
                      held.descriptor.offset == 0 && held.descriptor.length == 4096);
                CHECK(std::memcmp(shared_data.bytes, expected.data(), expected.size()) == 0);
                // Signal consumption, deliberately withhold lease identity/release acknowledgement.
                CHECK(connection.send(7, expected).publication == shared_status::ok);
                if (!terminate_peer)
                {
                    CHECK(connection.shutdown_send().publication == shared_status::ok);
                    connection.close();
                    ::_exit(0);
                }
                for (;;)
                {
                    ::pause();
                } // Parent terminates this deliberately stopped peer.
            }
            catch (const std::exception& failure)
            {
                std::fprintf(stderr, "lifecycle child: %s\n", failure.what());
                ::_exit(1);
            }
        }
        const auto deadline = now() + timeout_ns;
        while (server.state() == ipc_state::closed)
        {
            CHECK(listener.accept(server, {capacity, generation}, {}, deadline) ==
                  ipc_status::pending);
            tick(deadline);
        }
        while (server.state() != ipc_state::ready)
        {
            progress(server, deadline);
        }
        CHECK(server.peer().pid == child.pid && server.generation() == generation);
        if (previous_generation)
        {
            CHECK(previous.send(previous_generation, 1, {}) == error::stale_generation);
            ++counts.stale;
        }
        previous = server.sender();
        previous_generation = generation;
        std::uint8_t bytes[8]{};
        for (;;)
        {
            const auto message = server.receive(bytes);
            if (message.status == shared_status::empty)
            {
                tick(deadline);
                continue;
            }
            CHECK(message.status == shared_status::ok && message.contract_id == 7);
            CHECK(message.size == expected.size() &&
                  std::memcmp(bytes, expected.data(), expected.size()) == 0);
            ++counts.sent;
            ++counts.received;
            break;
        }
        if (terminate_peer)
        {
            CHECK(::kill(child.pid, SIGKILL) == 0);
            ++counts.killed;
        }
        else
        {
            ++counts.normal;
        }
        child.reap(terminate_peer, counts);
        CHECK(server.progress(now()) == ipc_status::peer_closed);
        CHECK(server.send(8, {}).publication == shared_status::closed);
        server.close(); // Peer death has been reaped; all local accesses are quiescent.
        // No devices/DMA exist in this fixture. wait4 proved child CPU access ended.
        // Stop/drain subscription before retirement; the publisher itself persists.
        const auto cleanup = publications.unsubscribe(1, subscription.subscription);
        CHECK(cleanup.removed && cleanup.leases_released == 1 && cleanup.dequeued == 1);
        ++counts.queued_released;
        CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
        const auto denied = ledger.retire_borrower(99, 2);
        CHECK(denied.status == ownership_status::permission_denied && denied.denied == 1 &&
              denied.retired == 0);
        ++counts.retirement_denied;
        CHECK(ledger.counts().leases == 2 &&
              counts.resources_reclaimed + 1 == counts.resources_registered);
        platform.quiescent = true; // Explicit platform proof installed only after reap/quiescence.
        const auto retired = ledger.retire_borrower(99, 2);
        CHECK(retired.status == ownership_status::ok && retired.matched == 1 &&
              retired.retired == 1);
        ++counts.held_retired;
        CHECK(ledger.retire_borrower(99, 2).matched == 0);
        const auto live_denied = ledger.retire_borrower(99, 3);
        CHECK(live_denied.status == ownership_status::permission_denied && live_denied.denied == 1);
        ++counts.retirement_denied;
        CHECK(ledger.counts().leases == 1 && ledger.counts().resources == 1);
        CHECK(counts.resources_reclaimed + 1 == counts.resources_registered);
        CHECK(std::memcmp(shared_data.bytes, expected.data(), expected.size()) == 0);
        platform.fail_reclaim = true;
        CHECK(ledger.release_lease(3, live.lease) == ownership_status::reclaim_failed);
        ++counts.live_released;
        CHECK(ledger.counts().leases == 0 && ledger.counts().pending_reclaims == 1);
        CHECK(ledger.release_lease(3, live.lease) == ownership_status::stale_handle);
        platform.fail_reclaim = false;
        CHECK(ledger.retry_reclaim(1, resource.descriptor) == ownership_status::ok);
        ++counts.reclaim_retries;
        CHECK(ledger.counts().resources == 0 && ledger.counts().producers == 0 &&
              ledger.counts().leases == 0 && ledger.counts().pending_reclaims == 0);
        CHECK(fd_count() == baseline);
        ++counts.reclaimed;
        ++counts.operations;
        sample(counts);
        pause_us(configuration.pace_us);
    }
    listener.close();
    CHECK(counts.killed + counts.normal == counts.operations && counts.reaped == counts.operations);
    CHECK(counts.killed == counts.operations / 2);
    CHECK(counts.reclaimed == counts.operations && counts.sent == counts.received);
    CHECK(counts.stale == (counts.operations ? counts.operations - 1 : 0));
    CHECK(counts.resources_registered == counts.operations &&
          counts.resources_reclaimed == counts.operations);
    CHECK(counts.leases_created ==
          counts.queued_released + counts.held_retired + counts.live_released);
    CHECK(counts.held_retired == counts.operations && counts.reclaim_retries == counts.operations);
    CHECK(counts.retirement_denied == 2 * counts.operations);
}
std::uint64_t number(const char* value)
{
    std::uint64_t result = 0;
    const auto end = value + std::strlen(value);
    const auto parsed = std::from_chars(value, end, result);
    CHECK(parsed.ec == std::errc{} && parsed.ptr == end);
    return result;
}
} // namespace
int main(int argc, char** argv)
{
    options configuration;
    totals counts;
    std::string failure;
    double elapsed = 0;
    try
    {
        for (int i = 1; i < argc; i += 2)
        {
            CHECK(i + 1 < argc);
            const std::string argument = argv[i];
            if (argument == "--mode")
            {
                configuration.mode = argv[i + 1];
            }
            else if (argument == "--report")
            {
                configuration.report = argv[i + 1];
            }
            else if (argument == "--seconds")
            {
                configuration.seconds = number(argv[i + 1]);
            }
            else if (argument == "--seed")
            {
                configuration.seed = number(argv[i + 1]);
            }
            else if (argument == "--operations")
            {
                configuration.operations = number(argv[i + 1]);
            }
            else if (argument == "--pace-us")
            {
                configuration.pace_us = number(argv[i + 1]);
                configuration.explicit_pace = true;
            }
            else
            {
                CHECK(false);
            }
        }
        CHECK(configuration.mode == "shared" || configuration.mode == "rpc" ||
              configuration.mode == "lifecycle");
        if (configuration.mode == "lifecycle" && !configuration.explicit_pace)
        {
            configuration.pace_us = 1000000;
        }
        CHECK(configuration.seconds > 0 && configuration.seconds <= 604800 &&
              configuration.pace_us <= 1000000);
        CHECK(configuration.seed != 0);
        errno = 0;
        CHECK(::nice(10) != -1 || errno == 0);
        counts.rss_initial = counts.rss_min = counts.rss_max = rss();
        counts.fd_initial = fd_count();
        counts.allocated_initial = counts.allocated_min = counts.allocated_max =
            ::mallinfo2().uordblks;
        const auto start = now();
        const auto end = start + configuration.seconds * 1000000000ULL;
        try
        {
            if (configuration.mode == "lifecycle")
            {
                lifecycle_campaign(configuration, counts, end);
            }
            else
            {
                shared_campaign(configuration, counts, end);
            }
        }
        catch (...)
        {
            elapsed = static_cast<double>(now() - start) / 1e9;
            throw;
        }
        elapsed = static_cast<double>(now() - start) / 1e9;
        sample(counts);
        counts.fd_final = fd_count();
        CHECK(counts.fd_initial == counts.fd_final);
        CHECK(counts.operations > 0);
    }
    catch (const std::exception& error)
    {
        failure = error.what();
        ++counts.failures;
        std::fprintf(stderr, "%s\n", failure.c_str());
    }
    char report[4000]{};
    std::snprintf(
        report, sizeof(report),
        "{\"schema\":1,\"mode\":\"%s\",\"passed\":%s,\"seed\":%llu,\"requested_seconds\":%llu,"
        "\"elapsed_seconds\":%.6f,\"operations_per_second\":%.3f,\"duration_met\":%s,\"operation_"
        "limit\":%llu,\"pace_us\":%llu,"
        "\"operations\":%llu,\"sent\":%llu,\"received\":%llu,\"responded\":%llu,\"cancelled\":%llu,"
        "\"expired\":%llu,\"late_responses\":%llu,\"full_rejections\":%llu,\"peers_killed\":%llu,"
        "\"peers_reaped\":%llu,\"peers_normal_exit\":%llu,"
        "\"connections_reclaimed\":%llu,\"stale_senders_rejected\":%llu,\"integrity_failures\":%"
        "llu,"
        "\"parent_rss_initial_kib\":%llu,\"parent_rss_final_kib\":%llu,\"parent_rss_min_kib\":%llu,"
        "\"parent_rss_max_kib\":%llu,\"child_peak_rss_kib\":%llu,\"fd_initial\":%zu,\"fd_final\":%"
        "zu,"
        "\"glibc_allocated_initial_bytes\":%zu,\"glibc_allocated_final_bytes\":%zu,\"glibc_"
        "allocated_min_bytes\":%zu,\"glibc_allocated_max_bytes\":%zu,\"resources_registered\":%llu,"
        "\"resources_reclaimed\":%llu,\"leases_created\":%llu,\"queued_leases_released\":%llu,"
        "\"held_leases_retired\":%llu,\"live_leases_released\":%llu,\"retirement_denied\":%llu,"
        "\"reclaim_retries\":%llu,\"whole_runtime_reconstructions\":0,\"allocation_"
        "instrumentation\":false}\n",
        configuration.mode.c_str(), counts.failures ? "false" : "true",
        static_cast<unsigned long long>(configuration.seed),
        static_cast<unsigned long long>(configuration.seconds), elapsed,
        elapsed > 0 ? static_cast<double>(counts.operations) / elapsed : 0.0,
        elapsed >= static_cast<double>(configuration.seconds) ? "true" : "false",
        static_cast<unsigned long long>(configuration.operations),
        static_cast<unsigned long long>(configuration.pace_us),
        static_cast<unsigned long long>(counts.operations),
        static_cast<unsigned long long>(counts.sent),
        static_cast<unsigned long long>(counts.received),
        static_cast<unsigned long long>(counts.responded),
        static_cast<unsigned long long>(counts.cancelled),
        static_cast<unsigned long long>(counts.expired),
        static_cast<unsigned long long>(counts.late),
        static_cast<unsigned long long>(counts.full_rejections),
        static_cast<unsigned long long>(counts.killed),
        static_cast<unsigned long long>(counts.reaped),
        static_cast<unsigned long long>(counts.normal),
        static_cast<unsigned long long>(counts.reclaimed),
        static_cast<unsigned long long>(counts.stale),
        static_cast<unsigned long long>(counts.failures),
        static_cast<unsigned long long>(counts.rss_initial),
        static_cast<unsigned long long>(counts.rss_final),
        static_cast<unsigned long long>(counts.rss_min),
        static_cast<unsigned long long>(counts.rss_max),
        static_cast<unsigned long long>(counts.child_max_rss), counts.fd_initial, counts.fd_final,
        counts.allocated_initial, counts.allocated_final, counts.allocated_min,
        counts.allocated_max, static_cast<unsigned long long>(counts.resources_registered),
        static_cast<unsigned long long>(counts.resources_reclaimed),
        static_cast<unsigned long long>(counts.leases_created),
        static_cast<unsigned long long>(counts.queued_released),
        static_cast<unsigned long long>(counts.held_retired),
        static_cast<unsigned long long>(counts.live_released),
        static_cast<unsigned long long>(counts.retirement_denied),
        static_cast<unsigned long long>(counts.reclaim_retries));
    std::fputs(report, stdout);
    if (!configuration.report.empty())
    {
        auto* file = std::fopen(configuration.report.c_str(), "w");
        if (!file)
        {
            return 2;
        }
        const auto written = std::fputs(report, file);
        const auto closed = std::fclose(file);
        if (written < 0 || closed != 0)
        {
            return 2;
        }
    }
    return counts.failures ? 1 : 0;
}

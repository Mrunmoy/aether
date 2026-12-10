// SPDX-License-Identifier: MIT
// Finite Linux measurement fixture. All runtime symbols resolve from installed SDKs.
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <aether/core/endpoints.hpp>
#include <aether/core/pubsub.hpp>
#include <aether/core/rpc.hpp>
#include <aether/transports/shared_publication.hpp>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <time.h>
using namespace aether::core;
using namespace aether::transports;
#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            std::fprintf(stderr, "CHECK %s:%d: %s errno=%d\n", __FILE__, __LINE__, #x, errno);     \
            std::_Exit(40);                                                                        \
        }                                                                                          \
    } while (false)
namespace
{
constexpr std::size_t maximum_consumers = 4, payload_size = 4096, warmups = 32, samples = 256;
struct alignas(64) lane
{
    alignas(64) std::array<std::byte, 512> region{};
    std::atomic<std::uint32_t> full{};
    std::array<std::uint8_t, 40> descriptor{};
    std::atomic<std::uint32_t> acknowledged{};
    lease_handle lease{};
    std::uint64_t read_done{}, checksum{};
    int tracer_before{-1}, tracer_after{-1};
};
struct shared_storage
{
    std::array<std::uint8_t, payload_size> payload{};
    std::uint64_t sequence{};
    std::array<lane, maximum_consumers> lanes{};
};
struct observation
{
    std::uint64_t begin{}, published{}, notified{}, reclaimed{};
    std::array<std::uint64_t, 4> reads{};
};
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
std::uint64_t stamp()
{
    timespec now{};
    CHECK(clock_gettime(CLOCK_MONOTONIC_RAW, &now) == 0);
    return static_cast<std::uint64_t>(now.tv_sec) * 1000000000ULL +
           static_cast<std::uint64_t>(now.tv_nsec);
}
void signal_fd(int fd)
{
    std::uint64_t one = 1;
    ssize_t rc;
    do
    {
        rc = write(fd, &one, sizeof(one));
    } while (rc < 0 && errno == EINTR);
    CHECK(rc == sizeof(one));
}
void wait_fd(int fd)
{
    std::uint64_t value{};
    ssize_t rc;
    do
    {
        rc = read(fd, &value, sizeof(value));
    } while (rc < 0 && errno == EINTR);
    CHECK(rc == sizeof(value) && value == 1);
}
std::size_t reclaims{};
ownership_status authorize(void*, std::uint64_t caller, std::uint64_t owner, std::uint64_t borrower,
                           buffer_descriptor, ownership_operation operation) noexcept
{
    // Trusted forked participants, fixed local identity policy; not authentication.
    if (operation == ownership_operation::release_lease)
        return caller == borrower ? ownership_status::ok : ownership_status::permission_denied;
    return caller == owner ? ownership_status::ok : ownership_status::permission_denied;
}
ownership_status reclaim(void*, buffer_descriptor) noexcept
{
    ++reclaims;
    return ownership_status::ok;
}
void put64(std::uint8_t* p, std::uint64_t v)
{
    for (unsigned i = 0; i < 8; ++i)
        p[i] = static_cast<std::uint8_t>(v >> (i * 8));
}
void native_descriptor(lane& l, buffer_descriptor d, std::size_t index)
{
    l.descriptor.fill(0);
    put64(l.descriptor.data() + 4, d.generation);
    put64(l.descriptor.data() + 12, d.offset);
    put64(l.descriptor.data() + 20, d.length);
    l.descriptor[28] = static_cast<std::uint8_t>(index);
    put64(l.descriptor.data() + 32, d.generation);
    l.full.store(1, std::memory_order_release);
}
} // namespace
int main(int argc, char** argv)
{
    CHECK(argc == 4);
    const bool aether = std::strcmp(argv[1], "aether") == 0;
    CHECK(aether || std::strcmp(argv[1], "native") == 0);
    const std::size_t count = std::strcmp(argv[2], "1") == 0 ? 1 : 4;
    CHECK(count == 1 || std::strcmp(argv[2], "4") == 0);
    CHECK(getpriority(PRIO_PROCESS, 0) == 19);
    alarm(30);
    const int parent_tracer_before = tracer_pid();
    const auto region_size = shared_region_size(1);
    CHECK(region_size.status == shared_status::ok && region_size.bytes <= 512);
    void* mapping = mmap(nullptr, sizeof(shared_storage), PROT_READ | PROT_WRITE,
                         MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    CHECK(mapping != MAP_FAILED);
    auto* shared = new (mapping) shared_storage;
    CHECK(shared->lanes[0].full.is_lock_free() && shared->lanes[0].acknowledged.is_lock_free());
    std::array<shared_channel, 4> queues;
    std::array<int, 4> requests{}, acks{};
    std::array<pid_t, 4> children{};
    std::array<resource_entry, 1> resources;
    std::array<lease_entry, 8> leases;
    ownership_ledger ledger(resources, leases, {nullptr, authorize, reclaim});
    std::array<subscription_entry, 4> entries;
    publisher publication(ledger, std::span(entries).first(count));
    std::array<subscription_handle, 4> subscriptions{};
    std::array<subscriber_delivery, 4> results{};
    for (std::size_t i = 0; i < count; ++i)
    {
        auto region = std::span(shared->lanes[i].region).first(region_size.bytes);
        CHECK(initialize_shared_region(region, 1, 1) == shared_status::ok);
        CHECK(queues[i].attach(region, 1) == shared_status::ok);
        if (aether)
        {
            const auto sub = publication.subscribe(7, i + 2, as_publication_queue(queues[i]));
            CHECK(sub.status == publication_status::ok);
            subscriptions[i] = sub.subscription;
        }
        requests[i] = eventfd(0, EFD_CLOEXEC);
        acks[i] = eventfd(0, EFD_CLOEXEC);
        CHECK(requests[i] >= 0 && acks[i] >= 0);
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        children[i] = fork();
        CHECK(children[i] >= 0);
        if (children[i] == 0)
        {
            alarm(30);
            auto& l = shared->lanes[i];
            l.tracer_before = tracer_pid();
            for (std::size_t round = 0; round < warmups + samples; ++round)
            {
                wait_fd(requests[i]);
                std::array<std::uint8_t, 40> wire{};
                if (aether)
                {
                    auto result = queues[i].receive(wire);
                    CHECK(result.status == shared_status::ok && result.size == wire.size() &&
                          result.contract_id == 7);
                }
                else
                {
                    CHECK(l.full.load(std::memory_order_acquire) == 1);
                    wire = l.descriptor;
                    l.full.store(0, std::memory_order_release);
                }
                const auto value = decode_publication(wire);
                CHECK(value.status == publication_status::ok && value.descriptor.index == 0 &&
                      value.descriptor.offset == 0 && value.descriptor.length == payload_size);
                CHECK(value.descriptor.generation == round + 1 && shared->sequence == round + 1);
                std::uint64_t sum = 0;
                for (std::size_t j = 0; j < payload_size; ++j)
                {
                    CHECK(shared->payload[j] == static_cast<std::uint8_t>(round + j));
                    sum += shared->payload[j];
                }
                l.lease = value.lease;
                l.checksum = sum;
                l.read_done = stamp();
                l.acknowledged.store(1, std::memory_order_release);
                signal_fd(acks[i]);
            }
            l.tracer_after = tracer_pid();
            std::_Exit(0);
        }
    }
    std::array<observation, samples> data{};
    std::array<std::uint64_t, 128> clocks{};
    for (auto& value : clocks)
    {
        auto start = stamp();
        value = stamp() - start;
    }
    for (std::size_t round = 0; round < warmups + samples; ++round)
    {
        shared->sequence = round + 1;
        std::uint64_t expected_sum = 0;
        for (std::size_t j = 0; j < payload_size; ++j)
        {
            shared->payload[j] = static_cast<std::uint8_t>(round + j);
            expected_sum += shared->payload[j];
        }
        buffer_descriptor descriptor{0, round + 1, 0, payload_size};
        if (aether)
        {
            auto value = ledger.register_resource(1, 1, payload_size);
            CHECK(value.status == ownership_status::ok);
            descriptor = value.descriptor;
        }
        const auto previous_reclaims = reclaims;
        std::size_t native_refs = 1;
        observation value;
        value.begin = stamp();
        if (aether)
        {
            const auto result =
                publication.publish(1, 7, descriptor, std::span(results).first(count));
            CHECK(result.status == publication_status::ok && result.delivered == count &&
                  result.rejected == 0);
        }
        else
            for (std::size_t i = 0; i < count; ++i)
            {
                CHECK(shared->lanes[i].full.load(std::memory_order_acquire) == 0);
                ++native_refs;
                native_descriptor(shared->lanes[i], descriptor, i);
            }
        value.published = stamp();
        // Diagnostic traversal intentionally outside the publication interval.
        if (aether)
        {
            const auto state = ledger.counts();
            CHECK(state.resources == 1 && state.producers == 1 && state.leases == count);
            CHECK(ledger.release_producer(1, descriptor) == ownership_status::ok);
        }
        else
        {
            CHECK(native_refs == count + 1);
            --native_refs;
        }
        for (std::size_t i = 0; i < count; ++i)
            signal_fd(requests[i]);
        value.notified = stamp();
        for (std::size_t i = 0; i < count; ++i)
        {
            wait_fd(acks[i]);
            auto& l = shared->lanes[i];
            CHECK(l.acknowledged.load(std::memory_order_acquire) == 1 &&
                  l.checksum == expected_sum);
            value.reads[i] = l.read_done;
            if (aether)
                CHECK(ledger.release_lease(i + 2, l.lease) == ownership_status::ok);
            else
            {
                CHECK(native_refs > 0);
                --native_refs;
                if (native_refs == 0)
                    ++reclaims;
            }
            l.acknowledged.store(0, std::memory_order_relaxed);
        }
        value.reclaimed = stamp();
        CHECK(reclaims == previous_reclaims + 1);
        if (aether)
        {
            const auto state = ledger.counts();
            CHECK(state.resources == 0 && state.producers == 0 && state.leases == 0 &&
                  state.pending_reclaims == 0);
        }
        if (round >= warmups)
            data[round - warmups] = value;
        timespec pause{0, 1000000};
        while (nanosleep(&pause, &pause) < 0)
            CHECK(errno == EINTR);
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        int status = 0;
        CHECK(waitpid(children[i], &status, 0) == children[i] && WIFEXITED(status) &&
              WEXITSTATUS(status) == 0);
    }
    // Quiesced consumer takeover: retain one full subscriber and verify isolated rejection.
    std::size_t probe_rejected = 0, probe_delivered = 0;
    std::uint64_t probe_ns = 0;
    if (aether)
    {
        auto resource = ledger.register_resource(1, 1, payload_size);
        CHECK(resource.status == ownership_status::ok);
        CHECK(publication.publish(1, 7, resource.descriptor, std::span(results).first(count))
                  .delivered == count);
        for (std::size_t i = 1; i < count; ++i)
        {
            auto value = publication.receive(subscriptions[i]);
            CHECK(value.status == publication_status::ok);
            CHECK(ledger.release_lease(i + 2, value.lease) == ownership_status::ok);
        }
        auto start = stamp();
        const auto result =
            publication.publish(1, 7, resource.descriptor, std::span(results).first(count));
        probe_ns = stamp() - start;
        probe_delivered = result.delivered;
        probe_rejected = result.rejected;
        CHECK(result.status == publication_status::ok && probe_delivered == count - 1 &&
              probe_rejected == 1);
        CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
        for (std::size_t i = 0; i < count; ++i)
        {
            auto value = publication.receive(subscriptions[i]);
            CHECK(value.status == publication_status::ok);
            CHECK(ledger.release_lease(i + 2, value.lease) == ownership_status::ok);
        }
        publication.shutdown();
        for (std::size_t i = 0; i < count; ++i)
            CHECK(publication.unsubscribe(1, subscriptions[i]).removed);
        CHECK(ledger.counts().resources == 0 && ledger.counts().leases == 0);
    }
    else
    {
        for (std::size_t i = 0; i < count; ++i)
            native_descriptor(shared->lanes[i], {0, 1, 0, payload_size}, i);
        for (std::size_t i = 1; i < count; ++i)
            shared->lanes[i].full.store(0, std::memory_order_release);
        auto start = stamp();
        for (std::size_t i = 0; i < count; ++i)
        {
            if (shared->lanes[i].full.load(std::memory_order_acquire) != 0)
                ++probe_rejected;
            else
            {
                native_descriptor(shared->lanes[i], {0, 1, 0, payload_size}, i);
                ++probe_delivered;
            }
        }
        probe_ns = stamp() - start;
        CHECK(probe_rejected == 1 && probe_delivered == count - 1);
        for (std::size_t i = 0; i < count; ++i)
            shared->lanes[i].full.store(0, std::memory_order_release);
    }
    const int parent_tracer_after = tracer_pid();
    const std::string directory = argv[3];
    auto* csv = std::fopen((directory + "/samples.csv").c_str(), "w");
    CHECK(csv);
    std::fprintf(csv,
                 "sample,begin_ns,published_ns,notified_ns,reclaimed_ns,read0_ns,read1_ns,read2_ns,"
                 "read3_ns,publish_ns,completion_ns,peak_references,final_references\n");
    for (std::size_t i = 0; i < samples; ++i)
    {
        const auto& v = data[i];
        std::fprintf(csv, "%zu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%zu,0\n", i,
                     (unsigned long long)v.begin, (unsigned long long)v.published,
                     (unsigned long long)v.notified, (unsigned long long)v.reclaimed,
                     (unsigned long long)v.reads[0], (unsigned long long)v.reads[1],
                     (unsigned long long)v.reads[2], (unsigned long long)v.reads[3],
                     (unsigned long long)(v.published - v.begin),
                     (unsigned long long)(v.reclaimed - v.begin), count + 1);
    }
    CHECK(std::fclose(csv) == 0);
    csv = std::fopen((directory + "/clock.csv").c_str(), "w");
    CHECK(csv);
    std::fprintf(csv, "sample,pair_ns\n");
    for (std::size_t i = 0; i < clocks.size(); ++i)
        std::fprintf(csv, "%zu,%llu\n", i, (unsigned long long)clocks[i]);
    CHECK(std::fclose(csv) == 0);
    auto* report = std::fopen((directory + "/summary.json").c_str(), "w");
    CHECK(report);
    std::fprintf(
        report,
        "{\"passed\":true,\"mode\":\"%s\",\"consumers\":%zu,\"samples\":%zu,\"warmups\":%zu,"
        "\"payload_bytes\":%zu,\"nice\":%d,\"mapping_bytes\":%zu,\"aether_queue_region_bytes\":%zu,"
        "\"native_slot_bytes\":%zu,\"descriptor_wire_bytes\":%zu,\"payload_copies_in_transport\":0,"
        "\"reclaims\":%zu,\"backpressure_probe\":{\"ns\":%llu,\"delivered\":%zu,\"rejected\":%zu},"
        "\"sizeof\":{\"channel\":%zu,\"slot\":%zu,\"endpoint_registry\":%zu,\"endpoint_entry\":%zu,"
        "\"publisher\":%zu,\"subscription_entry\":%zu,\"ownership_ledger\":%zu,\"resource_entry\":%"
        "zu,\"lease_entry\":%zu,\"shared_channel\":%zu,\"rpc_tracker\":%zu,\"pending_request\":%zu,"
        "\"lane\":%zu,\"observation\":%zu},\"verified_measured_eventfd_successes\":{\"writes\":%zu,"
        "\"reads\":%zu},\"tracer_pid\":{\"parent_before\":%d,\"parent_after\":%d,\"consumers_"
        "before\":[%d,%d,%d,%d],\"consumers_after\":[%d,%d,%d,%d]}}\n",
        aether ? "aether" : "native", count, samples, warmups, payload_size,
        getpriority(PRIO_PROCESS, 0), sizeof(shared_storage), count * region_size.bytes,
        sizeof(std::atomic<std::uint32_t>) + 40, k_publication_descriptor_size, reclaims,
        (unsigned long long)probe_ns, probe_delivered, probe_rejected, sizeof(channel),
        sizeof(message_slot), sizeof(endpoint_registry), sizeof(endpoint_entry), sizeof(publisher),
        sizeof(subscription_entry), sizeof(ownership_ledger), sizeof(resource_entry),
        sizeof(lease_entry), sizeof(shared_channel), sizeof(rpc_tracker), sizeof(pending_request),
        sizeof(lane), sizeof(observation), 2 * count * samples, 2 * count * samples,
        parent_tracer_before, parent_tracer_after, shared->lanes[0].tracer_before,
        shared->lanes[1].tracer_before, shared->lanes[2].tracer_before,
        shared->lanes[3].tracer_before, shared->lanes[0].tracer_after,
        shared->lanes[1].tracer_after, shared->lanes[2].tracer_after,
        shared->lanes[3].tracer_after);
    CHECK(std::fclose(report) == 0);
    for (std::size_t i = 0; i < count; ++i)
    {
        CHECK(close(requests[i]) == 0 && close(acks[i]) == 0);
    }
    shared->~shared_storage();
    CHECK(munmap(mapping, sizeof(shared_storage)) == 0);
    std::puts("AETHER FANOUT MEASUREMENT PASS");
}

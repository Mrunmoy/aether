// SPDX-License-Identifier: MIT
#include "aether/core/pubsub.hpp"
#include "aether/core/rpc.hpp"
#include "aether/transports/shared_publication.hpp"
#include "diagnostics_core.hpp"
#include "networking_core.hpp"
#include "sensor_configuration_core.hpp"
#include "storage_core.hpp"

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <new>
#include <signal.h>
#include <variant>

namespace
{
using namespace aether::core;
using namespace aether::transports;
constexpr std::size_t k_consumers = 4, k_resources = 128, k_bytes = 4096;
constexpr std::uint64_t k_tick = 25000000, k_second = 1000000000;
constexpr std::uint32_t k_topic = 7;
constexpr std::uint64_t k_block_checksum = (k_bytes / 256) * (255 * 256 / 2);
namespace sensor = aether::generated::sensor_configuration;
namespace storage_service = aether::generated::storage;
namespace networking = aether::generated::networking;
namespace diagnostics = aether::generated::diagnostics;
static_assert(sensor::k_service_id == 1001 && storage_service::k_service_id == 1002 &&
              networking::k_service_id == 1003 && diagnostics::k_service_id == 1004);
static_assert(sensor::k_schema_version == 1 && storage_service::k_schema_version == 1 &&
              networking::k_schema_version == 1 && diagnostics::k_schema_version == 1);
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "DAQ failure pid=%ld line=%d errno=%d\n", static_cast<long>(getpid()),
                     line, errno);
        std::abort();
    }
}
#define CHECK(x) check((x), __LINE__)
std::uint64_t now()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}
void signal(int fd)
{
    const std::uint64_t one = 1;
    const auto result = write(fd, &one, sizeof(one));
    CHECK(result == sizeof(one) || (result < 0 && errno == EAGAIN));
}
void drain(int fd)
{
    std::uint64_t count;
    const auto result = read(fd, &count, sizeof(count));
    CHECK(result == sizeof(count) || (result < 0 && errno == EAGAIN));
}
void wait(int fd, int milliseconds)
{
    pollfd item{fd, POLLIN, 0};
    const auto result = poll(&item, 1, milliseconds);
    CHECK(result >= 0 || errno == EINTR);
}
unsigned thread_count()
{
    auto* directory = opendir("/proc/self/task");
    CHECK(directory != nullptr);
    unsigned count = 0;
    while (const auto* entry = readdir(directory))
    {
        if (entry->d_name[0] != '.')
            ++count;
    }
    CHECK(closedir(directory) == 0);
    return count;
}
struct block
{
    std::uint64_t generation{}, sequence{};
    std::uint8_t bytes[k_bytes]{};
};
struct lane
{
    alignas(64) std::byte data[16384];
    alignas(64) std::byte acknowledgements[16384];
    alignas(64) std::byte requests[2048];
    alignas(64) std::byte responses[2048];
    std::uint64_t consumed{}, rpc_responses{}, stalls{}, wake_batches{}, checksum{};
    std::uint64_t typed_decoded{};
    std::uint16_t applied_gain{1};
    long maxrss{}, voluntary{}, involuntary{};
    unsigned threads{};
};
// These traits select generated APIs; no handwritten application byte codec is used.
struct sensor_role
{
    using client = sensor::client;
    using request = sensor::configure_gain_request;
    using response = sensor::configure_gain_response;
    using ticket = sensor::configure_gain_ticket;
    static constexpr auto service_id = sensor::k_service_id;
    static constexpr auto ok = sensor::codec_status::ok;
    static constexpr auto decode = &sensor::server::decode_configure_gain;
    static constexpr auto respond = &sensor::server::respond_configure_gain;
    static constexpr auto submit = &client::submit_configure_gain;
    static constexpr auto collect = &client::collect_configure_gain;
    static request make_request(std::uint64_t token, std::uint16_t gain)
    {
        return {gain, token};
    }
    static response execute(lane& record, const request& value)
    {
        CHECK(value.gain >= 1 && value.gain <= 1024);
        record.applied_gain = value.gain; // Configuration model, not hardware gain control.
        return {record.applied_gain, value.token};
    }
    static response sentinel()
    {
        return {UINT16_MAX, UINT64_MAX};
    }
    static void verify(const response& value, std::uint64_t token, std::uint16_t gain,
                       std::uint64_t, bool responded)
    {
        CHECK(value.applied_gain == (responded ? gain : UINT16_MAX));
        CHECK(value.echoed_token == (responded ? token : UINT64_MAX));
    }
};
struct storage_role
{
    using client = storage_service::client;
    using request = storage_service::get_status_request;
    using response = storage_service::get_status_response;
    using ticket = storage_service::get_status_ticket;
    static constexpr auto service_id = storage_service::k_service_id;
    static constexpr auto ok = storage_service::codec_status::ok;
    static constexpr auto decode = &storage_service::server::decode_get_status;
    static constexpr auto respond = &storage_service::server::respond_get_status;
    static constexpr auto submit = &client::submit_get_status;
    static constexpr auto collect = &client::collect_get_status;
    static request make_request(std::uint64_t token, std::uint16_t)
    {
        return {token};
    }
    static response execute(lane& record, const request& value)
    {
        return {record.consumed, value.token};
    }
    static response sentinel()
    {
        return {UINT64_MAX, UINT64_MAX};
    }
    static void verify(const response& value, std::uint64_t token, std::uint16_t,
                       std::uint64_t accepted, bool responded)
    {
        CHECK(value.echoed_token == (responded ? token : UINT64_MAX));
        CHECK(responded ? value.stored_blocks <= accepted : value.stored_blocks == UINT64_MAX);
    }
};
struct networking_role
{
    using client = networking::client;
    using request = networking::get_status_request;
    using response = networking::get_status_response;
    using ticket = networking::get_status_ticket;
    static constexpr auto service_id = networking::k_service_id;
    static constexpr auto ok = networking::codec_status::ok;
    static constexpr auto decode = &networking::server::decode_get_status;
    static constexpr auto respond = &networking::server::respond_get_status;
    static constexpr auto submit = &client::submit_get_status;
    static constexpr auto collect = &client::collect_get_status;
    static request make_request(std::uint64_t token, std::uint16_t)
    {
        return {token};
    }
    static response execute(lane& record, const request& value)
    {
        return {record.consumed, value.token};
    }
    static response sentinel()
    {
        return {UINT64_MAX, UINT64_MAX};
    }
    static void verify(const response& value, std::uint64_t token, std::uint16_t,
                       std::uint64_t accepted, bool responded)
    {
        CHECK(value.echoed_token == (responded ? token : UINT64_MAX));
        CHECK(responded ? value.packets <= accepted : value.packets == UINT64_MAX);
    }
};
struct diagnostics_role
{
    using client = diagnostics::client;
    using request = diagnostics::snapshot_request;
    using response = diagnostics::snapshot_response;
    using ticket = diagnostics::snapshot_ticket;
    static constexpr auto service_id = diagnostics::k_service_id;
    static constexpr auto ok = diagnostics::codec_status::ok;
    static constexpr auto decode = &diagnostics::server::decode_snapshot;
    static constexpr auto respond = &diagnostics::server::respond_snapshot;
    static constexpr auto submit = &client::submit_snapshot;
    static constexpr auto collect = &client::collect_snapshot;
    static request make_request(std::uint64_t token, std::uint16_t)
    {
        return {token};
    }
    static response execute(lane& record, const request& value)
    {
        return {record.checksum, value.token};
    }
    static response sentinel()
    {
        return {UINT64_MAX, UINT64_MAX};
    }
    static void verify(const response& value, std::uint64_t token, std::uint16_t,
                       std::uint64_t accepted, bool responded)
    {
        CHECK(value.echoed_token == (responded ? token : UINT64_MAX));
        CHECK(responded ? value.checksum <= accepted * k_block_checksum &&
                              value.checksum % k_block_checksum == 0
                        : value.checksum == UINT64_MAX);
    }
};
template <typename Operation>
auto for_role(std::size_t index, Operation operation)
{
    switch (index)
    {
        case 0: return operation.template operator()<sensor_role>();
        case 1: return operation.template operator()<storage_role>();
        case 2: return operation.template operator()<networking_role>();
        case 3: return operation.template operator()<diagnostics_role>();
        default: std::abort();
    }
}
struct shared
{
    lane lanes[k_consumers];
    block blocks[k_resources];
    std::uint64_t start{};
};
struct views
{
    shared_channel data, acknowledgements, requests, responses;
    void attach(lane& value)
    {
        CHECK(data.attach(value.data, 1) == shared_status::ok);
        CHECK(acknowledgements.attach(value.acknowledgements, 1) == shared_status::ok);
        CHECK(requests.attach(value.requests, 1) == shared_status::ok);
        CHECK(responses.attach(value.responses, 1) == shared_status::ok);
    }
};
struct platform
{
    shared* region;
    bool live[k_resources]{};
    std::uint64_t reclaimed{};
};
ownership_status authorize(void* pointer, std::uint64_t caller, std::uint64_t owner,
                           std::uint64_t borrower, buffer_descriptor descriptor,
                           ownership_operation operation) noexcept
{
    auto& value = *static_cast<platform*>(pointer);
    if (owner != 1 || descriptor.index >= k_resources || descriptor.offset != 0 ||
        descriptor.length != k_bytes || descriptor.generation == 0)
        return ownership_status::permission_denied;
    if (operation == ownership_operation::register_resource)
        return caller == 1 && !value.live[descriptor.index] ? ownership_status::ok
                                                            : ownership_status::permission_denied;
    if (!value.live[descriptor.index] ||
        value.region->blocks[descriptor.index].generation != descriptor.generation)
        return ownership_status::permission_denied;
    return caller == 1 || (operation == ownership_operation::release_lease && caller == borrower)
               ? ownership_status::ok
               : ownership_status::permission_denied;
}
ownership_status reclaim(void* pointer, buffer_descriptor descriptor) noexcept
{
    auto& value = *static_cast<platform*>(pointer);
    if (!value.live[descriptor.index])
        return ownership_status::reclaim_failed;
    value.live[descriptor.index] = false;
    ++value.reclaimed;
    return ownership_status::ok;
}
template <typename Role>
void consume(shared& region, std::size_t index, int own_wake, int parent_wake)
{
    auto& record = region.lanes[index];
    record.threads = thread_count();
    CHECK(record.threads == 1);
    views queue;
    queue.attach(record);
    bool was_stalled = false;
    std::uint64_t previous_sequence = 0;
    bool seen = false;
    for (;;)
    {
        drain(own_wake); // Acknowledge native readiness BEFORE checking queues.
        bool changed = false;
        std::array<typename Role::ticket, 8> requests{};
        std::array<typename Role::response, 8> responses{};
        std::size_t count = 0;
        for (; count < requests.size(); ++count)
        {
            std::uint8_t frame[64];
            const auto received = queue.requests.receive(frame);
            if (received.status == shared_status::empty || received.status == shared_status::closed)
                break;
            CHECK(received.status == shared_status::ok && received.contract_id == Role::service_id);
            typename Role::request request{};
            CHECK(Role::decode(received.contract_id, {frame, received.size}, request,
                               requests[count]) == Role::ok);
            CHECK((request.token >> 48) == index + 1 &&
                  (request.token & 0x0000ffffffffffffULL) != 0);
            responses[count] = Role::execute(record, request);
            ++record.typed_decoded;
        }
        // Bounded batch responds out of order, independently of storage stalls.
        while (count != 0)
        {
            --count;
            const auto response =
                Role::respond(as_sender(queue.responses), 1, requests[count], 0, responses[count]);
            CHECK(response.codec == Role::ok && response.transport == error::ok);
            ++record.rpc_responses;
            changed = true;
        }
        const auto current = now();
        const bool stalled = index == 1 && current >= region.start &&
                             (current - region.start) % (5 * k_second) < 2500000000ULL;
        if (stalled && !was_stalled)
            ++record.stalls;
        was_stalled = stalled;
        bool closed = false;
        bool budget_exhausted = false;
        if (!stalled)
        {
            // Bounded processing per activation preserves control-plane progress.
            for (unsigned n = 0; n < 64; ++n)
            {
                std::array<std::uint8_t, 40> frame{};
                const auto received = queue.data.receive(frame);
                if (received.status == shared_status::empty)
                    break;
                if (received.status == shared_status::closed)
                {
                    closed = true;
                    break;
                }
                CHECK(received.status == shared_status::ok && received.size == frame.size() &&
                      received.contract_id == k_topic);
                const auto delivery = decode_publication(frame);
                CHECK(delivery.status == publication_status::ok);
                CHECK(delivery.descriptor.index < k_resources && delivery.descriptor.offset == 0 &&
                      delivery.descriptor.length == k_bytes);
                const auto& data = region.blocks[delivery.descriptor.index];
                CHECK(data.generation == delivery.descriptor.generation);
                CHECK(!seen || data.sequence > previous_sequence);
                previous_sequence = data.sequence;
                seen = true;
                for (std::size_t byte = 0; byte < k_bytes; ++byte)
                {
                    CHECK(data.bytes[byte] == static_cast<std::uint8_t>(data.sequence + byte));
                    record.checksum += data.bytes[byte];
                }
                // Complete all payload reads before returning the 12-byte lease.
                CHECK(queue.acknowledgements.send(k_topic, std::span(frame).subspan(28)) ==
                      shared_status::ok);
                ++record.consumed;
                budget_exhausted = n == 63;
                changed = true;
            }
        }
        if (changed)
        {
            signal(parent_wake);
            ++record.wake_batches;
        }
        if (closed)
            break;
        if (budget_exhausted)
        {
            continue;
        }
        // Only the stalled storage process needs a deadline wake. All other
        // activations come from actual transport readiness, without periodic polls.
        const auto remaining =
            stalled ? 2500000000ULL - (current - region.start) % (5 * k_second) : 0;
        wait(own_wake, stalled ? static_cast<int>((remaining + 999999) / 1000000) : -1);
    }
    CHECK(queue.responses.shutdown() == shared_status::ok);
    CHECK(queue.acknowledgements.shutdown() == shared_status::ok);
    CHECK(thread_count() == 1);
    rusage usage{};
    CHECK(getrusage(RUSAGE_SELF, &usage) == 0);
    record.maxrss = usage.ru_maxrss;
    record.voluntary = usage.ru_nvcsw;
    record.involuntary = usage.ru_nivcsw;
    signal(parent_wake);
    _exit(0);
}
} // namespace

#include <optional>
namespace
{
struct outstanding
{
    request_key key{};
    std::variant<sensor_role::ticket, storage_role::ticket, networking_role::ticket,
                 diagnostics_role::ticket>
        typed_ticket{};
    std::uint64_t token{};
    std::uint16_t gain{};
    bool seen{};
};
struct peer
{
    views queues;
    pending_request pending[8];
    std::optional<rpc_tracker> rpc;
    outstanding requests[8];
    subscription_handle subscription{};
    std::uint64_t accepted{}, rejected{}, rpc_accepted{}, responded{}, cancelled{}, timed_out{},
        late{}, typed_verified{}, nonresponse_preserved{};
    int wake{-1};
    pid_t process{-1};
};
std::uint64_t decode(const std::uint8_t* data, unsigned bytes)
{
    std::uint64_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
        value |= static_cast<std::uint64_t>(data[i]) << (i * 8U);
    return value;
}
template <typename Role>
bool progress(peer& value, std::size_t index, ownership_ledger& ledger)
{
    for (unsigned n = 0; n < 128; ++n)
    {
        std::uint8_t frame[12];
        const auto received = value.queues.acknowledgements.receive(frame);
        if (received.status == shared_status::empty || received.status == shared_status::closed)
            break;
        CHECK(received.status == shared_status::ok && received.size == 12 &&
              received.contract_id == k_topic);
        const lease_handle lease{static_cast<std::uint32_t>(decode(frame, 4)),
                                 decode(frame + 4, 8)};
        CHECK(ledger.release_lease(index + 2, lease) == ownership_status::ok);
    }
    typename Role::client client(*value.rpc);
    for (unsigned n = 0; n < 8; ++n)
    {
        std::uint8_t frame[64];
        const auto received = value.queues.responses.receive(frame);
        if (received.status == shared_status::empty || received.status == shared_status::closed)
            break;
        CHECK(received.status == shared_status::ok && received.size >= k_rpc_response_prefix &&
              received.contract_id == Role::service_id);
        const auto status = client.accept_response(received.contract_id, {frame, received.size});
        CHECK(status == rpc_status::ok || status == rpc_status::late_response);
        if (status == rpc_status::late_response)
            ++value.late;
        bool found = false;
        for (auto& request : value.requests)
        {
            if (request.key.generation == decode(frame, 8) &&
                request.key.id == decode(frame + 8, 8))
            {
                CHECK(!request.seen);
                request.seen = true;
                found = true;
                break;
            }
        }
        CHECK(found);
    }
    CHECK(value.rpc->expire(now()) == rpc_status::ok);
    bool active = false;
    for (auto& request : value.requests)
    {
        if (request.key.id == 0)
            continue;
        const auto completion = value.rpc->poll(request.key);
        CHECK(completion.status == rpc_status::ok || completion.status == rpc_status::pending);
        if (request.seen && completion.state != rpc_state::pending)
        {
            const auto* ticket = std::get_if<typename Role::ticket>(&request.typed_ticket);
            CHECK(ticket != nullptr); // Retain the actual generated ticket; never relabel raw keys.
            auto response = Role::sentinel();
            const auto collected = (client.*Role::collect)(*ticket, response);
            CHECK(collected.codec == Role::ok);
            const auto result = collected.operation;
            CHECK(result.status == rpc_status::ok);
            Role::verify(response, request.token, request.gain, value.accepted,
                         result.state == rpc_state::responded);
            if (result.state == rpc_state::responded)
            {
                CHECK(result.remote_status == 0);
                ++value.typed_verified;
            }
            else
                ++value.nonresponse_preserved;
            if (result.state == rpc_state::responded)
                ++value.responded;
            else if (result.state == rpc_state::cancelled)
                ++value.cancelled;
            else if (result.state == rpc_state::timed_out)
                ++value.timed_out;
            else
                CHECK(false);
            request = {};
        }
        else
            active = true;
    }
    return active;
}
} // namespace

int main(int argc, char** argv)
{
    unsigned seconds = 8;
    if (argc == 2)
    {
        char* end;
        const auto parsed = std::strtoul(argv[1], &end, 10);
        CHECK(*end == '\0' && parsed >= 1 && parsed <= 28800);
        seconds = static_cast<unsigned>(parsed);
    }
    else
        CHECK(argc == 1);
    alarm(seconds + 30);
    CHECK(thread_count() == 1);
    void* mapping =
        mmap(nullptr, sizeof(shared), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    CHECK(mapping != MAP_FAILED);
    auto& region = *::new (mapping) shared{};
    peer peers[k_consumers];
    const auto parent_wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    CHECK(parent_wake >= 0);
    platform storage{&region};
    resource_entry resources[k_resources];
    lease_entry leases[k_resources * k_consumers];
    ownership_ledger ledger(resources, leases, {&storage, authorize, reclaim});
    subscription_entry subscriptions[k_consumers];
    publisher producer(ledger, subscriptions);
    region.start = now() + 200000000;
    for (std::size_t i = 0; i < k_consumers; ++i)
    {
        auto& value = peers[i];
        auto& lane = region.lanes[i];
        CHECK(initialize_shared_region(lane.data, i == 1 ? 64 : 16, 1) == shared_status::ok);
        CHECK(initialize_shared_region(lane.acknowledgements, 128, 1) == shared_status::ok);
        CHECK(initialize_shared_region(lane.requests, 8, 1) == shared_status::ok);
        CHECK(initialize_shared_region(lane.responses, 8, 1) == shared_status::ok);
        value.queues.attach(lane);
        value.rpc.emplace(as_sender(value.queues.requests), value.pending);
        const auto subscription =
            producer.subscribe(k_topic, i + 2, as_publication_queue(value.queues.data));
        CHECK(subscription.status == publication_status::ok);
        value.subscription = subscription.subscription;
        value.wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        CHECK(value.wake >= 0);
    }
    const auto parent_pid = getpid();
    for (std::size_t i = 0; i < k_consumers; ++i)
    {
        peers[i].process = fork();
        CHECK(peers[i].process >= 0);
        if (peers[i].process == 0)
        {
            CHECK(prctl(PR_SET_PDEATHSIG, SIGTERM) == 0);
            CHECK(getppid() == parent_pid);
            alarm(seconds + 30);
            for (std::size_t j = 0; j < k_consumers; ++j)
                if (j != i)
                    CHECK(close(peers[j].wake) == 0);
            for_role(i,
                     [&]<typename Role> { consume<Role>(region, i, peers[i].wake, parent_wake); });
        }
    }
    std::uint64_t next_tick = region.start, next_rpc = region.start, produced = 0;
    std::size_t peak_resources = 0, peak_leases = 0;
    bool closing = false;
    std::uint64_t next_report = region.start + 60 * k_second;
    for (;;)
    {
        drain(parent_wake);
        bool active = false;
        for (std::size_t i = 0; i < k_consumers; ++i)
            active |=
                for_role(i, [&]<typename Role> { return progress<Role>(peers[i], i, ledger); });
        const auto current = now();
        CHECK(current < region.start + (seconds + 15ULL) * k_second);
        bool wake[k_consumers]{};
        if (current >= next_tick && next_tick < region.start + seconds * k_second)
        {
            const auto resource = ledger.register_resource(1, 1, k_bytes);
            CHECK(resource.status == ownership_status::ok);
            auto& data = region.blocks[resource.descriptor.index];
            storage.live[resource.descriptor.index] = true;
            data.generation = resource.descriptor.generation;
            data.sequence = produced;
            for (std::size_t i = 0; i < k_bytes; ++i)
                data.bytes[i] = static_cast<std::uint8_t>(produced + i);
            subscriber_delivery outcomes[k_consumers];
            const auto result = producer.publish(1, k_topic, resource.descriptor, outcomes);
            CHECK(result.status == publication_status::ok && result.matched == k_consumers &&
                  result.cleanup_pending == 0);
            for (std::size_t i = 0; i < k_consumers; ++i)
            {
                if (outcomes[i].status == publication_status::ok)
                {
                    ++peers[i].accepted;
                    wake[i] = true;
                }
                else
                {
                    CHECK(outcomes[i].status == publication_status::queue_rejected &&
                          outcomes[i].queue_status == error::full);
                    ++peers[i].rejected;
                }
            }
            CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
            ++produced;
            next_tick += k_tick;
        }
        if (current >= next_rpc && next_rpc < region.start + seconds * k_second)
        {
            for (std::size_t index = 0; index < k_consumers; ++index)
            {
                auto& value = peers[index];
                for_role(index,
                         [&]<typename Role>
                         {
                             typename Role::client client(*value.rpc);
                             for (unsigned n = 0; n < 4; ++n)
                             {
                                 outstanding* slot = nullptr;
                                 for (auto& item : value.requests)
                                     if (item.key.id == 0)
                                     {
                                         slot = &item;
                                         break;
                                     }
                                 CHECK(slot != nullptr);
                                 const auto token = (static_cast<std::uint64_t>(index + 1) << 48) |
                                                    (value.rpc_accepted + 1);
                                 const auto gain =
                                     static_cast<std::uint16_t>(1 + value.rpc_accepted % 1024);
                                 const auto submitted = (client.*Role::submit)(
                                     Role::make_request(token, gain),
                                     {true, n == 2 ? current : current + k_second});
                                 CHECK(submitted.codec == Role::ok &&
                                       submitted.operation.status == rpc_status::ok);
                                 slot->key = submitted.operation.key;
                                 slot->typed_ticket = submitted.ticket;
                                 slot->token = token;
                                 slot->gain = gain;
                                 ++value.rpc_accepted;
                                 if (n == 1)
                                     CHECK(value.rpc->cancel(submitted.operation.key) ==
                                           rpc_status::ok);
                             }
                             CHECK(value.rpc->expire(current) == rpc_status::ok);
                         });
            }
            for (auto& flag : wake)
                flag = true;
            next_rpc += k_second;
        }
        if (!closing && current >= region.start + seconds * k_second &&
            next_tick >= region.start + seconds * k_second)
        {
            closing = true;
            producer.shutdown();
            for (auto& value : peers)
            {
                CHECK(value.queues.data.shutdown() == shared_status::ok);
                CHECK(value.queues.requests.shutdown() == shared_status::ok);
            }
            for (auto& flag : wake)
                flag = true;
        }
        for (std::size_t i = 0; i < k_consumers; ++i)
            if (wake[i])
                signal(peers[i].wake);
        const auto counts = ledger.counts();
        if (counts.resources > peak_resources)
            peak_resources = counts.resources;
        if (counts.leases > peak_leases)
            peak_leases = counts.leases;
        if (current >= next_report)
        {
            rusage sample{};
            CHECK(getrusage(RUSAGE_SELF, &sample) == 0);
            std::printf("HEARTBEAT elapsed_ns=%llu produced=%llu live_resources=%zu "
                        "live_leases=%zu maxrss_kib=%ld\n",
                        static_cast<unsigned long long>(current - region.start),
                        static_cast<unsigned long long>(produced), counts.resources, counts.leases,
                        sample.ru_maxrss);
            CHECK(std::fflush(stdout) == 0);
            next_report += 60 * k_second;
        }
        if (closing && !active && counts.resources == 0)
            break;
        // Recheck time on every return; absolute schedule avoids cumulative drift.
        const auto until =
            closing || next_tick <= current ? 0 : (next_tick - current + 999999) / 1000000;
        wait(parent_wake, closing ? 1000 : static_cast<int>(until));
    }
    for (std::size_t i = 0; i < k_consumers; ++i)
    {
        auto& value = peers[i];
        int status;
        CHECK(waitpid(value.process, &status, 0) == value.process && WIFEXITED(status) &&
              WEXITSTATUS(status) == 0);
        CHECK(value.accepted + value.rejected == produced &&
              value.accepted == region.lanes[i].consumed);
        CHECK(value.rpc_accepted == value.responded + value.cancelled + value.timed_out);
        CHECK(value.rpc_accepted == region.lanes[i].rpc_responses &&
              value.rpc_accepted == region.lanes[i].typed_decoded);
        CHECK(value.typed_verified == value.responded &&
              value.nonresponse_preserved == value.cancelled + value.timed_out);
        const auto service_id = for_role(i, []<typename Role> { return Role::service_id; });
        std::printf("consumer=%zu typed_service=%u schema=1 method=1 typed_decoded=%llu "
                    "typed_verified=%llu nonresponse_preserved=%llu\n",
                    i, service_id, static_cast<unsigned long long>(region.lanes[i].typed_decoded),
                    static_cast<unsigned long long>(value.typed_verified),
                    static_cast<unsigned long long>(value.nonresponse_preserved));
        CHECK(producer.unsubscribe(1, value.subscription).removed);
        CHECK(close(value.wake) == 0);
        std::printf("consumer=%zu threads=%u maxrss_kib=%ld voluntary_switches=%ld "
                    "involuntary_switches=%ld\n",
                    i, region.lanes[i].threads, region.lanes[i].maxrss, region.lanes[i].voluntary,
                    region.lanes[i].involuntary);
        std::printf("consumer=%zu accepted=%llu rejected=%llu rpc=%llu responded=%llu "
                    "cancelled=%llu timeout=%llu late=%llu stalls=%llu wake_batches=%llu\n",
                    i, static_cast<unsigned long long>(value.accepted),
                    static_cast<unsigned long long>(value.rejected),
                    static_cast<unsigned long long>(value.rpc_accepted),
                    static_cast<unsigned long long>(value.responded),
                    static_cast<unsigned long long>(value.cancelled),
                    static_cast<unsigned long long>(value.timed_out),
                    static_cast<unsigned long long>(value.late),
                    static_cast<unsigned long long>(region.lanes[i].stalls),
                    static_cast<unsigned long long>(region.lanes[i].wake_batches));
    }
    CHECK(storage.reclaimed == produced && ledger.counts().leases == 0);
    CHECK(thread_count() == 1);
    rusage usage{};
    CHECK(getrusage(RUSAGE_SELF, &usage) == 0);
    std::printf(
        "PASS seconds=%u produced=%llu reclaimed=%llu peak_resources=%zu peak_leases=%zu "
        "configured_acquisition_bytes_per_second=163840 shared_bytes=%zu parent_maxrss_kib=%ld "
        "parent_voluntary_switches=%ld parent_involuntary_switches=%ld\n",
        seconds, static_cast<unsigned long long>(produced),
        static_cast<unsigned long long>(storage.reclaimed), peak_resources, peak_leases,
        sizeof(shared), usage.ru_maxrss, usage.ru_nvcsw, usage.ru_nivcsw);
    std::printf("elapsed_ns=%llu parent_threads=1 integrity_failures=0 remaining_resources=0 "
                "remaining_leases=0\n",
                static_cast<unsigned long long>(now() - region.start));
    CHECK(now() >= region.start + seconds * k_second);
    CHECK(close(parent_wake) == 0);
    CHECK(munmap(mapping, sizeof(shared)) == 0);
}

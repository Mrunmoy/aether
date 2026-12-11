// SPDX-License-Identifier: MIT
#include "aether/core/pubsub.hpp"

#include <cstdio>
#include <cstdlib>

namespace
{
using namespace aether::core;

constexpr std::size_t k_block_bytes = 4096;
constexpr std::size_t k_resource_capacity = 128;
constexpr std::size_t k_lease_capacity = 512;
constexpr std::size_t k_subscribers = 4;
constexpr std::size_t k_storage = 1;
constexpr std::size_t k_storage_capacity = 64;
constexpr std::size_t k_ticks = 1000;
constexpr std::size_t k_tick_ms = 25;
constexpr std::size_t k_cycle_ticks = 200;
constexpr std::size_t k_stall_ticks = 100;
constexpr std::uint64_t k_producer = 1;
constexpr std::uint64_t k_borrowers[k_subscribers]{2, 3, 4, 5};
constexpr std::uint32_t k_acquisition_topic = 1;

void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "DAQ model check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

struct platform_state
{
    std::uint8_t payload[k_resource_capacity][k_block_bytes]{};
    std::uint64_t generation[k_resource_capacity]{};
    bool live[k_resource_capacity]{};
    std::size_t active_reads[k_resource_capacity]{};
    bool seen[k_subscribers][k_ticks]{};
    std::size_t reclaimed{};
};

struct subscriber_counts
{
    std::size_t accepted{};
    std::size_t rejected{};
    std::size_t consumed{};
};

ownership_status authorize(void* context, std::uint64_t caller, std::uint64_t owner,
                           std::uint64_t borrower, buffer_descriptor descriptor,
                           ownership_operation operation) noexcept
{
    const auto& state = *static_cast<platform_state*>(context);
    if (owner != k_producer || descriptor.index >= k_resource_capacity || descriptor.offset != 0 ||
        descriptor.length != k_block_bytes || descriptor.generation == 0)
    {
        return ownership_status::permission_denied;
    }
    if (operation == ownership_operation::register_resource)
    {
        return caller == k_producer && borrower == k_producer && !state.live[descriptor.index] &&
                       descriptor.generation > state.generation[descriptor.index]
                   ? ownership_status::ok
                   : ownership_status::permission_denied;
    }
    if (!state.live[descriptor.index] ||
        descriptor.generation != state.generation[descriptor.index])
    {
        return ownership_status::permission_denied;
    }
    if (operation == ownership_operation::borrow)
    {
        return caller == k_producer && borrower >= 2 && borrower <= 5
                   ? ownership_status::ok
                   : ownership_status::permission_denied;
    }
    if (operation == ownership_operation::release_lease)
    {
        return borrower >= 2 && borrower <= 5 && (caller == borrower || caller == k_producer)
                   ? ownership_status::ok
                   : ownership_status::permission_denied;
    }
    return caller == k_producer && borrower == k_producer ? ownership_status::ok
                                                          : ownership_status::permission_denied;
}

ownership_status reclaim(void* context, buffer_descriptor descriptor) noexcept
{
    auto& state = *static_cast<platform_state*>(context);
    if (descriptor.index >= k_resource_capacity || descriptor.offset != 0 ||
        descriptor.length != k_block_bytes || !state.live[descriptor.index] ||
        state.generation[descriptor.index] != descriptor.generation ||
        state.active_reads[descriptor.index] != 0)
    {
        return ownership_status::reclaim_failed;
    }
    state.live[descriptor.index] = false;
    ++state.reclaimed;
    return ownership_status::ok;
}

std::uint8_t pattern(std::uint32_t block, std::size_t offset)
{
    if (offset < 4)
    {
        return static_cast<std::uint8_t>((block >> (offset * 8U)) & 0xffU);
    }
    return static_cast<std::uint8_t>((static_cast<std::size_t>(block) * 31 + offset * 17) % 251);
}

void consume(platform_state& state, ownership_ledger& ledger, publisher& producer,
             subscription_handle subscription, std::size_t subscriber, subscriber_counts& counts)
{
    const auto received = producer.receive(subscription);
    CHECK(received.status == publication_status::ok);
    const auto descriptor = received.descriptor;
    CHECK(descriptor.index < k_resource_capacity);
    CHECK(descriptor.offset == 0 && descriptor.length == k_block_bytes);
    CHECK(state.live[descriptor.index] &&
          state.generation[descriptor.index] == descriptor.generation);
    ++state.active_reads[descriptor.index];
    const std::uint8_t* bytes = state.payload[descriptor.index];
    std::uint32_t block = 0;
    for (std::size_t i = 0; i < 4; ++i)
    {
        block |= static_cast<std::uint32_t>(bytes[i]) << (i * 8U);
    }
    CHECK(block < k_ticks && !state.seen[subscriber][block]);
    for (std::size_t i = 0; i < k_block_bytes; ++i)
    {
        CHECK(bytes[i] == pattern(block, i));
    }
    state.seen[subscriber][block] = true;
    ++counts.consumed;
    --state.active_reads[descriptor.index];
    CHECK(ledger.release_lease(k_borrowers[subscriber], received.lease) == ownership_status::ok);
}
} // namespace

int main()
{
    platform_state state;
    resource_entry resources[k_resource_capacity];
    lease_entry leases[k_lease_capacity];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    subscription_entry subscriptions[k_subscribers];
    publisher producer(ledger, subscriptions);
    message_slot dsp_slots[1];
    message_slot storage_slots[k_storage_capacity];
    message_slot network_slots[1];
    message_slot diagnostic_slots[1];
    channel dsp(dsp_slots);
    channel storage(storage_slots);
    channel network(network_slots);
    channel diagnostic(diagnostic_slots);
    channel* queues[k_subscribers]{&dsp, &storage, &network, &diagnostic};
    subscription_handle handles[k_subscribers];
    subscriber_counts counts[k_subscribers];
    bool storage_rejected[k_ticks]{};
    for (std::size_t i = 0; i < k_subscribers; ++i)
    {
        const auto subscribed = producer.subscribe(k_acquisition_topic, k_borrowers[i], *queues[i]);
        CHECK(subscribed.status == publication_status::ok);
        handles[i] = subscribed.subscription;
    }
    const auto initial = ledger.counts();
    CHECK(initial.resources == 0 && initial.producers == 0 && initial.leases == 0 &&
          initial.pending_reclaims == 0);
    std::size_t registrations = 0;
    std::size_t producer_releases = 0;
    std::size_t acquired_leases = 0;
    std::size_t peak_resources = 0;
    std::size_t peak_leases = 0;
    subscriber_delivery results[k_subscribers];

    for (std::uint32_t tick = 0; tick < k_ticks; ++tick)
    {
        const auto registered = ledger.register_resource(k_producer, k_producer, k_block_bytes);
        CHECK(registered.status == ownership_status::ok);
        ++registrations;
        const auto descriptor = registered.descriptor;
        CHECK(!state.live[descriptor.index]);
        state.live[descriptor.index] = true;
        state.generation[descriptor.index] = descriptor.generation;
        for (std::size_t byte = 0; byte < k_block_bytes; ++byte)
        {
            state.payload[descriptor.index][byte] = pattern(tick, byte);
        }
        const auto published =
            producer.publish(k_producer, k_acquisition_topic, descriptor, results);
        CHECK(published.status == publication_status::ok && published.matched == k_subscribers);
        CHECK(published.delivered + published.rejected == k_subscribers);
        CHECK(published.cleanup_pending == 0 && published.reclaim_failures == 0);
        acquired_leases += published.delivered;
        for (std::size_t i = 0; i < k_subscribers; ++i)
        {
            CHECK(results[i].subscription.index == handles[i].index);
            CHECK(results[i].subscription.generation == handles[i].generation);
            if (results[i].status == publication_status::ok)
            {
                ++counts[i].accepted;
            }
            else
            {
                CHECK(i == k_storage && results[i].status == publication_status::queue_rejected);
                CHECK(results[i].queue_status == error::full);
                ++counts[i].rejected;
                storage_rejected[tick] = true;
            }
        }
        const auto active = ledger.counts();
        CHECK(active.producers == 1 && active.pending_reclaims == 0);
        peak_resources = active.resources > peak_resources ? active.resources : peak_resources;
        peak_leases = active.leases > peak_leases ? active.leases : peak_leases;
        CHECK(ledger.release_producer(k_producer, descriptor) == ownership_status::ok);
        ++producer_releases;

        for (std::size_t i = 0; i < k_subscribers; ++i)
        {
            if (i != k_storage)
            {
                CHECK(queues[i]->pending() == 1);
                consume(state, ledger, producer, handles[i], i, counts[i]);
            }
        }
        if (tick % k_cycle_ticks >= k_stall_ticks)
        {
            for (std::size_t drained = 0; drained < 2 && storage.pending() != 0; ++drained)
            {
                consume(state, ledger, producer, handles[k_storage], k_storage, counts[k_storage]);
            }
        }
        const auto retained = ledger.counts();
        CHECK(retained.producers == 0 && retained.pending_reclaims == 0);
        CHECK(retained.leases == storage.pending() && retained.resources == storage.pending());
        CHECK(retained.resources + state.reclaimed == registrations);
    }

    producer.shutdown();
    for (std::size_t drained = 0; drained < k_storage_capacity && storage.pending() != 0; ++drained)
    {
        consume(state, ledger, producer, handles[k_storage], k_storage, counts[k_storage]);
    }
    CHECK(storage.pending() == 0);
    std::size_t consumed_leases = 0;
    for (std::size_t i = 0; i < k_subscribers; ++i)
    {
        CHECK(counts[i].accepted + counts[i].rejected == k_ticks);
        CHECK(counts[i].consumed == counts[i].accepted);
        if (i != k_storage)
        {
            CHECK(counts[i].accepted == k_ticks && counts[i].rejected == 0);
        }
        consumed_leases += counts[i].consumed;
        for (std::size_t tick = 0; tick < k_ticks; ++tick)
        {
            CHECK(state.seen[i][tick] == (i != k_storage || !storage_rejected[tick]));
        }
        const auto cleanup = producer.unsubscribe(k_producer, handles[i]);
        CHECK(cleanup.status == publication_status::ok && cleanup.removed);
        CHECK(cleanup.dequeued == 0 && cleanup.leases_released == 0 &&
              cleanup.reclaim_failures == 0);
    }
    const auto final = ledger.counts();
    CHECK(final.resources == 0 && final.producers == 0 && final.leases == 0 &&
          final.pending_reclaims == 0);
    CHECK(registrations == k_ticks && producer_releases == registrations &&
          state.reclaimed == registrations);
    CHECK(acquired_leases == consumed_leases);
    CHECK(counts[k_storage].accepted == 815 && counts[k_storage].rejected == 185);
    for (std::size_t i = 0; i < k_resource_capacity; ++i)
    {
        CHECK(!state.live[i] && state.active_reads[i] == 0);
    }

    const std::size_t caller_storage = sizeof(state) + sizeof(resources) + sizeof(leases) +
                                       sizeof(subscriptions) + sizeof(dsp_slots) +
                                       sizeof(storage_slots) + sizeof(network_slots) +
                                       sizeof(diagnostic_slots) + sizeof(handles) + sizeof(counts) +
                                       sizeof(storage_rejected) + sizeof(results) + sizeof(queues);
    const std::size_t communication_objects = sizeof(ledger) + sizeof(producer) + sizeof(dsp) +
                                              sizeof(storage) + sizeof(network) +
                                              sizeof(diagnostic);
    std::printf("DAQ deterministic host model: %zu ticks x %zu ms = %zu simulated ms\n", k_ticks,
                k_tick_ms, k_ticks * k_tick_ms);
    std::printf("Source: %zu-byte blocks, 160 KiB/s logical rate; five 2500 ms storage stalls\n",
                k_block_bytes);
    std::printf("Initial resources/producers/leases/pending_reclaims: %zu/%zu/%zu/%zu\n",
                initial.resources, initial.producers, initial.leases, initial.pending_reclaims);
    const char* names[k_subscribers]{"DSP", "storage", "network", "diagnostics"};
    for (std::size_t i = 0; i < k_subscribers; ++i)
    {
        std::printf("%s: accepted=%zu rejected=%zu consumed=%zu\n", names[i], counts[i].accepted,
                    counts[i].rejected, counts[i].consumed);
    }
    std::printf("Registered=%zu producer_releases=%zu reclaimed=%zu leases_acquired=%zu "
                "leases_released=%zu\n",
                registrations, producer_releases, state.reclaimed, acquired_leases,
                consumed_leases);
    std::printf("Peak resources=%zu/%zu leases=%zu/%zu; final=%zu/%zu/%zu/%zu\n", peak_resources,
                k_resource_capacity, peak_leases, k_lease_capacity, final.resources,
                final.producers, final.leases, final.pending_reclaims);
    std::printf("Footprint: caller storage=%zu bytes (payload arrays=%zu); communication "
                "objects=%zu bytes\n",
                caller_storage, sizeof(state.payload), communication_objects);
    std::printf(
        "Object sizes: resource=%zu lease=%zu subscription=%zu message_slot=%zu channel=%zu\n",
        sizeof(resource_entry), sizeof(lease_entry), sizeof(subscription_entry),
        sizeof(message_slot), sizeof(channel));
    std::printf("PASS: all delivered bytes verified; logical-time model, not measured throughput "
                "or process qualification\n");
}

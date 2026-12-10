// SPDX-License-Identifier: MIT
#include "aether/core/pubsub.hpp"

#include <cstdio>
#include <cstdlib>

namespace
{
using namespace aether::core;

void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Publication check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

struct platform_state
{
    bool deny_release{};
    bool fail_reclaim{};
    std::size_t reclaims{};
};

ownership_status authorize(void* context, std::uint64_t caller, std::uint64_t owner,
                           std::uint64_t borrower, buffer_descriptor,
                           ownership_operation operation) noexcept
{
    const auto& state = *static_cast<platform_state*>(context);
    if (operation == ownership_operation::release_lease)
    {
        return !state.deny_release && (caller == owner || caller == borrower)
                   ? ownership_status::ok
                   : ownership_status::permission_denied;
    }
    return caller == owner ? ownership_status::ok : ownership_status::permission_denied;
}

ownership_status reclaim(void* context, buffer_descriptor) noexcept
{
    auto& state = *static_cast<platform_state*>(context);
    ++state.reclaims;
    return state.fail_reclaim ? ownership_status::reclaim_failed : ownership_status::ok;
}

void independent_subscribers()
{
    platform_state state;
    resource_entry resources[1];
    lease_entry leases[4];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    const auto resource = ledger.register_resource(1, 1, 163840);
    CHECK(resource.status == ownership_status::ok);
    subscription_entry subscriptions[2];
    publisher producer(ledger, subscriptions);
    message_slot slow_slots[1];
    message_slot fast_slots[2];
    channel slow_queue(slow_slots);
    channel fast_queue(fast_slots);
    const auto slow = producer.subscribe(7, 2, slow_queue);
    CHECK(slow.status == publication_status::ok);
    CHECK(producer.subscribe(8, 4, slow_queue).status == publication_status::queue_in_use);
    const auto fast = producer.subscribe(7, 3, fast_queue);
    CHECK(fast.status == publication_status::ok);
    message_slot extra_slots[1];
    channel extra(extra_slots);
    CHECK(producer.subscribe(7, 4, extra).status == publication_status::full);
    subscriber_delivery results[2];
    results[0].status = publication_status::stopped;
    auto published = producer.publish(1, 7, resource.descriptor, {results, 1});
    CHECK(published.status == publication_status::insufficient_results && published.matched == 2);
    CHECK(results[0].status == publication_status::stopped);
    CHECK(ledger.counts().leases == 0 && slow_queue.pending() == 0 && fast_queue.pending() == 0);
    published = producer.publish(1, 8, resource.descriptor, {});
    CHECK(published.status == publication_status::ok && published.matched == 0);
    published = producer.publish(1, 7, resource.descriptor, results);
    CHECK(published.status == publication_status::ok && published.delivered == 2 &&
          published.rejected == 0);
    CHECK(ledger.counts().leases == 2);
    const auto in_flight = producer.receive(fast.subscription);
    CHECK(in_flight.status == publication_status::ok);
    CHECK(in_flight.descriptor.length == resource.descriptor.length);
    CHECK(in_flight.descriptor.generation == resource.descriptor.generation);
    buffer_descriptor second = resource.descriptor;
    second.offset = 1024;
    second.length = 4096;
    published = producer.publish(1, 7, second, results);
    CHECK(published.delivered == 1 && published.rejected == 1);
    CHECK(results[0].status == publication_status::queue_rejected &&
          results[0].queue_status == error::full);
    CHECK(results[1].status == publication_status::ok);
    CHECK(ledger.counts().leases == 3);
    CHECK(slow_queue.pending() == 1 && fast_queue.pending() == 1);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    CHECK(state.reclaims == 0);
    producer.shutdown();
    CHECK(producer.publish(1, 7, second, results).status == publication_status::stopped);
    CHECK(producer.subscribe(7, 4, extra).status == publication_status::stopped);
    const auto fast_cleanup = producer.unsubscribe(1, fast.subscription);
    CHECK(fast_cleanup.status == publication_status::ok && fast_cleanup.removed);
    CHECK(fast_cleanup.dequeued == 1 && fast_cleanup.leases_released == 1);
    CHECK(ledger.counts().leases == 2 && state.reclaims == 0);
    const auto slow_cleanup = producer.unsubscribe(1, slow.subscription);
    CHECK(slow_cleanup.status == publication_status::ok && slow_cleanup.removed);
    CHECK(slow_cleanup.dequeued == 1 && slow_cleanup.leases_released == 1);
    CHECK(ledger.counts().leases == 1 && state.reclaims == 0);
    // Removing subscribers cannot retire the lease already held by a consumer.
    CHECK(ledger.release_lease(3, in_flight.lease) == ownership_status::ok);
    CHECK(ledger.counts().resources == 0 && ledger.counts().leases == 0 && state.reclaims == 1);
    CHECK(producer.receive(slow.subscription).status == publication_status::stale_subscription);
}

void lease_exhaustion_and_reuse()
{
    platform_state state;
    resource_entry resources[1];
    lease_entry leases[1];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    const auto resource = ledger.register_resource(1, 1, 99);
    CHECK(resource.status == ownership_status::ok);
    subscription_entry entries[2];
    publisher producer(ledger, entries);
    message_slot first_slots[1];
    message_slot second_slots[1];
    channel first_queue(first_slots);
    channel second_queue(second_slots);
    const auto first = producer.subscribe(1, 2, first_queue);
    const auto second = producer.subscribe(1, 3, second_queue);
    CHECK(first.status == publication_status::ok && second.status == publication_status::ok);
    subscriber_delivery results[2];
    auto published = producer.publish(99, 1, resource.descriptor, results);
    CHECK(published.delivered == 0 && published.rejected == 2);
    CHECK(results[0].ownership == ownership_status::permission_denied);
    CHECK(ledger.counts().leases == 0);
    buffer_descriptor view = resource.descriptor;
    view.offset = 5;
    view.length = 7;
    published = producer.publish(1, 1, view, results);
    CHECK(published.delivered == 1 && published.rejected == 1);
    CHECK(results[1].status == publication_status::ownership_rejected);
    CHECK(results[1].ownership == ownership_status::full);
    const auto delivery = producer.receive(first.subscription);
    CHECK(delivery.status == publication_status::ok);
    CHECK(delivery.descriptor.index == resource.descriptor.index);
    CHECK(delivery.descriptor.offset == 5 && delivery.descriptor.length == 7);
    CHECK(ledger.release_lease(2, delivery.lease) == ownership_status::ok);
    CHECK(producer.unsubscribe(1, first.subscription).removed);
    const auto replacement = producer.subscribe(2, 4, first_queue);
    CHECK(replacement.status == publication_status::ok);
    CHECK(replacement.subscription.index == first.subscription.index);
    CHECK(replacement.subscription.generation == first.subscription.generation + 1);
    CHECK(producer.receive(first.subscription).status == publication_status::stale_subscription);
    CHECK(producer.unsubscribe(1, first.subscription).status ==
          publication_status::stale_subscription);
    published = producer.publish(1, 1, resource.descriptor, results);
    CHECK(published.matched == 1 && published.delivered == 1);
    CHECK(results[0].subscription.index == second.subscription.index);
    CHECK(producer.unsubscribe(1, second.subscription).leases_released == 1);
    CHECK(producer.unsubscribe(1, replacement.subscription).removed);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    CHECK(state.reclaims == 1);
}

void retained_rollback_and_reclaim()
{
    platform_state state;
    resource_entry resources[1];
    lease_entry leases[1];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    const auto resource = ledger.register_resource(1, 1, 12);
    CHECK(resource.status == ownership_status::ok);
    subscription_entry entries[1];
    publisher producer(ledger, entries);
    message_slot slots[1];
    channel queue(slots);
    const auto subscription = producer.subscribe(1, 2, queue);
    CHECK(subscription.status == publication_status::ok);
    CHECK(queue.close(1) == error::ok);
    subscriber_delivery results[1];
    state.deny_release = true;
    auto published = producer.publish(1, 1, resource.descriptor, results);
    CHECK(published.delivered == 0 && published.rejected == 1 && published.cleanup_pending == 1);
    CHECK(results[0].queue_status == error::closed);
    CHECK(results[0].ownership == ownership_status::permission_denied);
    CHECK(ledger.counts().leases == 1);
    published = producer.publish(1, 1, resource.descriptor, results);
    CHECK(published.cleanup_pending == 1 && ledger.counts().leases == 1);
    CHECK(producer.retry_cleanup(1, subscription.subscription).status ==
          publication_status::cleanup_pending);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    state.deny_release = false;
    state.fail_reclaim = true;
    const auto cleanup = producer.retry_cleanup(1, subscription.subscription);
    CHECK(cleanup.status == publication_status::reclaim_failed && cleanup.leases_released == 1);
    CHECK(cleanup.reclaim_failures == 1 && cleanup.ownership == ownership_status::reclaim_failed);
    CHECK(ledger.counts().leases == 0 && ledger.counts().pending_reclaims == 1);
    CHECK(producer.retry_cleanup(1, subscription.subscription).leases_released == 0);
    CHECK(producer.unsubscribe(1, subscription.subscription).removed);
    state.fail_reclaim = false;
    CHECK(ledger.retry_reclaim(1, resource.descriptor) == ownership_status::ok);
    CHECK(ledger.counts().resources == 0 && state.reclaims == 2);
}

void interrupted_unsubscribe()
{
    platform_state state;
    resource_entry resources[1];
    lease_entry leases[1];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    const auto resource = ledger.register_resource(1, 1, 12);
    CHECK(resource.status == ownership_status::ok);
    subscription_entry entries[1];
    publisher producer(ledger, entries);
    message_slot slots[1];
    channel queue(slots);
    const auto subscription = producer.subscribe(1, 2, queue);
    CHECK(subscription.status == publication_status::ok);
    subscriber_delivery results[1];
    CHECK(producer.publish(1, 1, resource.descriptor, results).delivered == 1);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    state.deny_release = true;
    auto cleanup = producer.unsubscribe(1, subscription.subscription);
    CHECK(cleanup.status == publication_status::cleanup_pending && !cleanup.removed);
    CHECK(cleanup.dequeued == 1 && cleanup.leases_released == 0);
    CHECK(queue.pending() == 0 && ledger.counts().leases == 1);
    CHECK(producer.receive(subscription.subscription).status == publication_status::stopped);
    CHECK(producer.publish(1, 1, resource.descriptor, {}).matched == 0);
    state.deny_release = false;
    state.fail_reclaim = true;
    cleanup = producer.unsubscribe(1, subscription.subscription);
    CHECK(cleanup.status == publication_status::reclaim_failed && cleanup.removed);
    CHECK(cleanup.dequeued == 0 && cleanup.leases_released == 1 && cleanup.reclaim_failures == 1);
    CHECK(ledger.counts().pending_reclaims == 1 && ledger.counts().leases == 0);
    state.fail_reclaim = false;
    CHECK(ledger.retry_reclaim(1, resource.descriptor) == ownership_status::ok);
}

void multiple_reclaim_failures()
{
    platform_state state;
    resource_entry resources[2];
    lease_entry leases[2];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    const auto first = ledger.register_resource(1, 1, 10);
    const auto second = ledger.register_resource(1, 1, 20);
    CHECK(first.status == ownership_status::ok && second.status == ownership_status::ok);
    subscription_entry entries[1];
    publisher producer(ledger, entries);
    message_slot slots[2];
    channel queue(slots);
    const auto subscription = producer.subscribe(1, 2, queue);
    CHECK(subscription.status == publication_status::ok);
    subscriber_delivery results[1];
    CHECK(producer.publish(1, 1, first.descriptor, results).delivered == 1);
    CHECK(producer.publish(1, 1, second.descriptor, results).delivered == 1);
    CHECK(ledger.release_producer(1, first.descriptor) == ownership_status::ok);
    CHECK(ledger.release_producer(1, second.descriptor) == ownership_status::ok);
    state.fail_reclaim = true;
    const auto cleanup = producer.unsubscribe(1, subscription.subscription);
    CHECK(cleanup.status == publication_status::reclaim_failed && cleanup.removed);
    CHECK(cleanup.dequeued == 2 && cleanup.leases_released == 2 && cleanup.reclaim_failures == 2);
    CHECK(ledger.counts().pending_reclaims == 2 && ledger.counts().leases == 0);
    state.fail_reclaim = false;
    CHECK(ledger.retry_reclaim(1, first.descriptor) == ownership_status::ok);
    CHECK(ledger.retry_reclaim(1, second.descriptor) == ownership_status::ok);
    CHECK(ledger.counts().resources == 0);
}

void injected_queue_validation()
{
    platform_state state;
    resource_entry resources[1];
    lease_entry leases[1];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    subscription_entry entries[1];
    publisher producer(ledger, entries);
    message_slot slots[1];
    channel queue(slots);
    auto adapter = as_publication_queue(queue);
    auto invalid = adapter;
    invalid.receive = nullptr;
    CHECK(producer.subscribe(1, 2, invalid).status == publication_status::invalid_argument);
    invalid = adapter;
    invalid.inspect = [](void*) noexcept
    { return publication_queue_state{error::transport_failure}; };
    CHECK(producer.subscribe(1, 2, invalid).status == publication_status::invalid_argument);
    const auto subscription = producer.subscribe(1, 2, adapter);
    CHECK(subscription.status == publication_status::ok);
    CHECK(producer.subscribe(2, 3, adapter).status == publication_status::queue_in_use);
    CHECK(producer.unsubscribe(1, subscription.subscription).removed);
    CHECK(decode_publication({}).status == publication_status::malformed_descriptor);
    std::uint8_t bytes[k_publication_descriptor_size]{};
    CHECK(decode_publication(bytes).status == publication_status::malformed_descriptor);
    bytes[4] = 1;
    bytes[32] = 1;
    CHECK(decode_publication(bytes).status == publication_status::ok);
    for (unsigned i = 12; i < 20; ++i)
    {
        bytes[i] = 255;
    }
    bytes[20] = 1;
    CHECK(decode_publication(bytes).status == publication_status::malformed_descriptor);
}
} // namespace

int main()
{
    independent_subscribers();
    lease_exhaustion_and_reuse();
    retained_rollback_and_reclaim();
    interrupted_unsubscribe();
    multiple_reclaim_failures();
    injected_queue_validation();
    std::printf("publication tests passed; subscription=%zu bytes, publisher=%zu bytes\n",
                sizeof(subscription_entry), sizeof(publisher));
}

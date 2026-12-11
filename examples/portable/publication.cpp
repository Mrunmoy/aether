// SPDX-License-Identifier: MIT
#include "aether/core/pubsub.hpp"
#include "check.hpp"
using namespace aether::core;
int main()
{
    // Local backing memory, mapped here by the application. The ledger does not
    // provide an OS mapping or authenticate identities for another process.
    const std::uint8_t payload[]{10, 20, 30, 40};
    unsigned reclaimed = 0;
    resource_entry resources[1];
    lease_entry leases[4];
    ownership_ledger ledger(
        resources, leases,
        {&reclaimed,
         [](void*, std::uint64_t caller, std::uint64_t owner, std::uint64_t borrower,
            buffer_descriptor, ownership_operation operation) noexcept
         {
             const bool allowed =
                 caller == owner ||
                 (operation == ownership_operation::release_lease && caller == borrower);
             return allowed ? ownership_status::ok : ownership_status::permission_denied;
         },
         [](void* context, buffer_descriptor) noexcept
         {
             ++*static_cast<unsigned*>(context); // Backing storage can now be reused.
             return ownership_status::ok;
         }});
    const auto resource = ledger.register_resource(1, 1, sizeof(payload));
    REQUIRE(resource.status == ownership_status::ok);
    message_slot fast_slots[1], slow_slots[1];
    channel fast_queue(fast_slots), slow_queue(slow_slots);
    subscription_entry subscriptions[2];
    publisher source(ledger, subscriptions);
    const auto fast = source.subscribe(30, 2, fast_queue);
    const auto slow = source.subscribe(30, 3, slow_queue);
    REQUIRE(fast.status == publication_status::ok && slow.status == publication_status::ok);
    subscriber_delivery results[2];
    auto sent = source.publish(1, 30, resource.descriptor, results);
    REQUIRE(sent.status == publication_status::ok && sent.delivered == 2);
    const auto consume = [&](subscription_handle subscription, std::uint64_t owner)
    {
        const auto item = source.receive(subscription);
        REQUIRE(item.status == publication_status::ok);
        REQUIRE(item.descriptor.index == resource.descriptor.index &&
                item.descriptor.generation == resource.descriptor.generation);
        REQUIRE(item.descriptor.offset == 0 && item.descriptor.length == sizeof(payload));
        REQUIRE(payload[item.descriptor.offset] ==
                10); // Read shared backing bytes, not a queue copy.
        REQUIRE(ledger.release_lease(owner, item.lease) == ownership_status::ok);
    };
    consume(fast.subscription, 2);
    // Slow subscriber retains its queued lease; fast consumer remains independent.
    sent = source.publish(1, 30, resource.descriptor, results);
    REQUIRE(sent.status == publication_status::ok && sent.delivered == 1 && sent.rejected == 1);
    REQUIRE(results[1].queue_status == error::full);
    REQUIRE(ledger.release_producer(1, resource.descriptor) == ownership_status::ok &&
            reclaimed == 0);
    source.shutdown();
    consume(fast.subscription, 2);
    consume(slow.subscription, 3);
    const auto fast_cleanup = source.unsubscribe(1, fast.subscription);
    const auto slow_cleanup = source.unsubscribe(1, slow.subscription);
    REQUIRE(fast_cleanup.status == publication_status::ok && fast_cleanup.removed);
    REQUIRE(slow_cleanup.status == publication_status::ok && slow_cleanup.removed);
    REQUIRE(reclaimed == 1 && ledger.counts().resources == 0 && ledger.counts().leases == 0);
    REQUIRE(fast_queue.close(fast_queue.generation()) == error::ok);
    REQUIRE(slow_queue.close(slow_queue.generation()) == error::ok);
    std::puts("publication: slow subscriber backpressured; all leases reclaimed");
}

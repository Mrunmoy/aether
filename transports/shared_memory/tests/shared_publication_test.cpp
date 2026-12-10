// SPDX-License-Identifier: MIT
#include "aether/transports/shared_publication.hpp"

#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace
{
using namespace aether::core;
using namespace aether::transports;
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "Shared publication check failed at %d\n", line);
        std::abort();
    }
}
#define CHECK(x) check((x), __LINE__)
struct shared_storage
{
    alignas(64) std::byte fast[512];
    alignas(64) std::byte slow[512];
    alignas(64) std::byte acknowledgements[512];
    std::uint8_t payload[4096];
};
struct state
{
    unsigned reclaimed{};
};
ownership_status authorize(void*, std::uint64_t caller, std::uint64_t owner, std::uint64_t borrower,
                           buffer_descriptor, ownership_operation operation) noexcept
{
    return caller == owner ||
                   (operation == ownership_operation::release_lease && caller == borrower)
               ? ownership_status::ok
               : ownership_status::permission_denied;
}
ownership_status reclaim(void* context, buffer_descriptor) noexcept
{
    ++static_cast<state*>(context)->reclaimed;
    return ownership_status::ok;
}
} // namespace

int main()
{
    alarm(20);
    auto* region =
        static_cast<shared_storage*>(mmap(nullptr, sizeof(shared_storage), PROT_READ | PROT_WRITE,
                                          MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    CHECK(region != MAP_FAILED);
    CHECK(initialize_shared_region(region->fast, 1, 1) == shared_status::ok);
    CHECK(initialize_shared_region(region->slow, 1, 1) == shared_status::ok);
    CHECK(initialize_shared_region(region->acknowledgements, 1, 1) == shared_status::ok);
    for (std::size_t i = 0; i < sizeof(region->payload); ++i)
    {
        region->payload[i] = static_cast<std::uint8_t>(i);
    }
    shared_channel fast, slow, acknowledgements;
    CHECK(fast.attach(region->fast, 1) == shared_status::ok);
    CHECK(slow.attach(region->slow, 1) == shared_status::ok);
    CHECK(acknowledgements.attach(region->acknowledgements, 1) == shared_status::ok);
    state platform;
    resource_entry resources[1];
    lease_entry leases[3];
    ownership_ledger ledger(resources, leases, {&platform, authorize, reclaim});
    const auto resource = ledger.register_resource(1, 1, sizeof(region->payload));
    CHECK(resource.status == ownership_status::ok);
    subscription_entry subscriptions[2];
    publisher producer(ledger, subscriptions);
    const auto fast_subscription = producer.subscribe(9, 2, as_publication_queue(fast));
    const auto slow_subscription = producer.subscribe(9, 3, as_publication_queue(slow));
    CHECK(fast_subscription.status == publication_status::ok);
    CHECK(slow_subscription.status == publication_status::ok);
    const auto child = fork();
    CHECK(child >= 0);
    if (child == 0)
    {
        alarm(15);
        for (unsigned n = 0; n < 32; ++n)
        {
            std::array<std::uint8_t, 40> bytes{};
            shared_receive_result result;
            do
            {
                result = fast.receive(bytes);
                if (result.status == shared_status::empty)
                    std::this_thread::yield();
            } while (result.status == shared_status::empty);
            CHECK(result.status == shared_status::ok && result.size == bytes.size() &&
                  result.contract_id == 9);
            const auto delivery = decode_publication(bytes);
            CHECK(delivery.status == publication_status::ok);
            CHECK(delivery.descriptor.index == 0 && delivery.descriptor.generation == 1);
            CHECK(delivery.descriptor.offset == 0 &&
                  delivery.descriptor.length == sizeof(region->payload));
            for (std::size_t i = 0; i < sizeof(region->payload); ++i)
            {
                CHECK(region->payload[i] == static_cast<std::uint8_t>(i));
            }
            // Acknowledge only after all borrowed accesses have ended.
            CHECK(acknowledgements.send(10, std::span(bytes).subspan(28)) == shared_status::ok);
        }
        _exit(0);
    }
    subscriber_delivery results[2];
    for (unsigned n = 0; n < 32; ++n)
    {
        const auto published = producer.publish(1, 9, resource.descriptor, results);
        CHECK(published.delivered == (n == 0 ? 2U : 1U));
        CHECK(published.rejected == (n == 0 ? 0U : 1U));
        std::array<std::uint8_t, 12> ack{};
        shared_receive_result received;
        do
        {
            received = acknowledgements.receive(ack);
            if (received.status == shared_status::empty)
                std::this_thread::yield();
        } while (received.status == shared_status::empty);
        CHECK(received.status == shared_status::ok && received.size == ack.size() &&
              received.contract_id == 10);
        lease_handle lease{};
        for (unsigned i = 0; i < 4; ++i)
            lease.index |= static_cast<std::uint32_t>(ack[i]) << (8U * i);
        for (unsigned i = 0; i < 8; ++i)
            lease.generation |= static_cast<std::uint64_t>(ack[4 + i]) << (8U * i);
        CHECK(ledger.release_lease(2, lease) == ownership_status::ok);
    }
    int status;
    CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    CHECK(platform.reclaimed == 0 && ledger.counts().leases == 1);
    // The child has exited; producer may now take over its consumer role.
    CHECK(producer.unsubscribe(1, fast_subscription.subscription).removed);
    CHECK(producer.unsubscribe(1, slow_subscription.subscription).leases_released == 1);
    CHECK(platform.reclaimed == 1 && ledger.counts().resources == 0);
    CHECK(munmap(region, sizeof(shared_storage)) == 0);
    std::puts("Shared publication passed: fast=32 slow=1 rejected=31 payload copies=0 reclaims=1");
}

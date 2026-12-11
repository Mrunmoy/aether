// SPDX-License-Identifier: MIT
#include "aether/transports/shared_publication.hpp"

#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <signal.h>

namespace
{
using namespace aether::core;
using namespace aether::transports;
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "Borrower termination check failed at %d\n", line);
        std::abort();
    }
}
#define CHECK(x) check((x), __LINE__)
struct platform_state
{
    bool quiescent{};
    bool fail_reclaim{};
    unsigned reclaims{};
};
ownership_status authorize(void* pointer, std::uint64_t caller, std::uint64_t owner,
                           std::uint64_t borrower, buffer_descriptor,
                           ownership_operation operation) noexcept
{
    const auto& state = *static_cast<platform_state*>(pointer);
    if (operation == ownership_operation::retire_borrower)
        return caller == 99 && borrower == 2 && state.quiescent
                   ? ownership_status::ok
                   : ownership_status::permission_denied;
    return caller == owner ||
                   (operation == ownership_operation::release_lease && caller == borrower)
               ? ownership_status::ok
               : ownership_status::permission_denied;
}
ownership_status reclaim(void* pointer, buffer_descriptor) noexcept
{
    auto& state = *static_cast<platform_state*>(pointer);
    ++state.reclaims;
    return state.fail_reclaim ? ownership_status::reclaim_failed : ownership_status::ok;
}
} // namespace
int main()
{
    alarm(15);
    auto* mapping = static_cast<std::byte*>(
        mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    CHECK(mapping != MAP_FAILED);
    CHECK(initialize_shared_region({mapping, 4096}, 2, 1) == shared_status::ok);
    shared_channel queue;
    CHECK(queue.attach({mapping, 4096}, 1) == shared_status::ok);
    platform_state state;
    resource_entry resources[1];
    lease_entry leases[3];
    ownership_ledger ledger(resources, leases, {&state, authorize, reclaim});
    const auto resource = ledger.register_resource(1, 1, 4096);
    CHECK(resource.status == ownership_status::ok);
    const auto active = ledger.borrow(1, 3, resource.descriptor);
    CHECK(active.status == ownership_status::ok);
    subscription_entry entries[1];
    publisher producer(ledger, entries);
    const auto subscription = producer.subscribe(7, 2, as_publication_queue(queue));
    CHECK(subscription.status == publication_status::ok);
    subscriber_delivery result[1];
    CHECK(producer.publish(1, 7, resource.descriptor, result).delivered == 1);
    CHECK(producer.publish(1, 7, resource.descriptor, result).delivered == 1);
    int ready[2];
    CHECK(pipe(ready) == 0);
    const auto child = fork();
    CHECK(child >= 0);
    if (child == 0)
    {
        alarm(10);
        CHECK(close(ready[0]) == 0);
        std::array<std::uint8_t, 40> bytes{};
        const auto received = queue.receive(bytes);
        CHECK(received.status == shared_status::ok);
        CHECK(decode_publication(bytes).status == publication_status::ok);
        // Deliberately retain the lease without disclosing its identity to parent.
        const char one = 1;
        CHECK(write(ready[1], &one, 1) == 1);
        for (;;)
            pause();
    }
    CHECK(close(ready[1]) == 0);
    char one;
    CHECK(read(ready[0], &one, 1) == 1 && one == 1);
    CHECK(close(ready[0]) == 0);
    CHECK(kill(child, SIGKILL) == 0);
    int status;
    CHECK(waitpid(child, &status, 0) == child && WIFSIGNALED(status) &&
          WTERMSIG(status) == SIGKILL);
    // All CPU access by this child is now gone; this fixture owns no DMA devices.
    producer.shutdown();
    const auto cleanup = producer.unsubscribe(1, subscription.subscription);
    CHECK(cleanup.removed && cleanup.leases_released == 1);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    const auto denied = ledger.retire_borrower(99, 2);
    CHECK(denied.status == ownership_status::permission_denied && denied.matched == 1 &&
          denied.retired == 0);
    CHECK(ledger.counts().leases == 2 && state.reclaims == 0);
    state.quiescent = true;
    const auto retired = ledger.retire_borrower(99, 2);
    CHECK(retired.status == ownership_status::ok && retired.retired == 1);
    CHECK(ledger.counts().leases == 1 && state.reclaims == 0);
    CHECK(ledger.retire_borrower(99, 2).matched == 0);
    CHECK(ledger.retire_borrower(99, 3).denied == 1);
    CHECK(ledger.counts().leases == 1); // The live consumer remains protected.
    CHECK(ledger.release_lease(3, active.lease) == ownership_status::ok);
    CHECK(ledger.counts().resources == 0 && state.reclaims == 1);
    const auto second = ledger.register_resource(1, 1, 4096);
    CHECK(second.status == ownership_status::ok);
    const auto held = ledger.borrow(1, 2, second.descriptor);
    CHECK(held.status == ownership_status::ok);
    CHECK(ledger.release_producer(1, second.descriptor) == ownership_status::ok);
    state.fail_reclaim = true;
    const auto failed = ledger.retire_borrower(99, 2);
    CHECK(failed.status == ownership_status::reclaim_failed && failed.retired == 1 &&
          failed.reclaim_failures == 1);
    CHECK(ledger.counts().leases == 0 && ledger.counts().pending_reclaims == 1);
    CHECK(ledger.release_lease(2, held.lease) == ownership_status::stale_handle);
    state.fail_reclaim = false;
    CHECK(ledger.retry_reclaim(1, second.descriptor) == ownership_status::ok);
    CHECK(ledger.counts().resources == 0);
    CHECK(munmap(mapping, 4096) == 0);
    std::puts("Killed borrower recovery preserved active consumer and retired inaccessible lease");
}

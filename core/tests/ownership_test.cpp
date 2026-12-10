// SPDX-License-Identifier: MIT
#include "aether/core/ownership.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
using namespace aether::core;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Ownership check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
struct platform_state
{
    std::size_t reclaim_calls{};
    bool fail{};
    buffer_descriptor last{};
    ownership_status authorization_result{ownership_status::ok};
    std::size_t authorization_calls{};
    std::uint64_t last_owner{};
    std::uint64_t last_borrower{};
    buffer_descriptor candidate{};
    ownership_operation operation{ownership_operation::register_resource};
    std::uint64_t mapped_owner{};
    std::uint64_t mapped_generation{};
};
ownership_status authorize(void* context, std::uint64_t caller, std::uint64_t owner,
                           std::uint64_t borrower, buffer_descriptor descriptor,
                           ownership_operation operation) noexcept
{
    auto& state = *static_cast<platform_state*>(context);
    ++state.authorization_calls;
    state.last_owner = owner;
    state.last_borrower = borrower;
    state.candidate = descriptor;
    state.operation = operation;
    if (state.authorization_result != ownership_status::ok)
    {
        return state.authorization_result;
    }
    const auto expected = operation == ownership_operation::release_lease ? borrower : owner;
    if (caller != expected)
    {
        return ownership_status::permission_denied;
    }
    if (operation == ownership_operation::register_resource ||
        operation == ownership_operation::transfer_producer)
    {
        state.mapped_owner = operation == ownership_operation::transfer_producer ? borrower : owner;
        state.mapped_generation = descriptor.generation;
    }
    return ownership_status::ok;
}
ownership_status reclaim(void* context, buffer_descriptor descriptor) noexcept
{
    auto& state = *static_cast<platform_state*>(context);
    ++state.reclaim_calls;
    state.last = descriptor;
    return state.fail ? ownership_status::reclaim_failed : ownership_status::ok;
}
} // namespace

int main()
{
    using namespace aether::core;
    platform_state state;
    const ownership_platform platform{&state, authorize, reclaim};
    ownership_ledger invalid({}, {}, platform);
    CHECK(invalid.register_resource(1, 1, 100).status == ownership_status::invalid_argument);
    resource_entry resources[1];
    lease_entry leases[1];
    ownership_ledger ledger(resources, leases, platform);
    CHECK(ledger.register_resource(2, 1, 100).status == ownership_status::permission_denied);
    const auto resource = ledger.register_resource(1, 1, 100);
    CHECK(resource.status == ownership_status::ok);
    CHECK(resource.descriptor.generation == 1);
    CHECK(ledger.register_resource(1, 1, 100).status == ownership_status::full);
    CHECK(ledger.retry_reclaim(1, resource.descriptor) == ownership_status::busy);
    CHECK(ledger.counts().resources == 1 && ledger.counts().producers == 1);
    auto range = resource.descriptor;
    range.offset = 90;
    range.length = 10;
    CHECK(ledger.borrow(2, 2, range).status == ownership_status::permission_denied);
    const auto lease = ledger.borrow(1, 2, range);
    CHECK(lease.status == ownership_status::ok);
    CHECK(ledger.borrow(1, 3, range).status == ownership_status::full);
    CHECK(ledger.counts().leases == 1);
    CHECK(ledger.release_producer(1, range) == ownership_status::invalid_argument);
    CHECK(ledger.release_producer(2, resource.descriptor) == ownership_status::permission_denied);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::producer_released);
    CHECK(ledger.borrow(1, 3, range).status == ownership_status::producer_released);
    CHECK(ledger.counts().producers == 0 && ledger.counts().leases == 1);
    CHECK(ledger.retry_reclaim(1, resource.descriptor) == ownership_status::busy);
    CHECK(state.reclaim_calls == 0);
    CHECK(ledger.release_lease(3, lease.lease) == ownership_status::permission_denied);
    CHECK(ledger.counts().leases == 1);
    CHECK(ledger.release_lease(2, lease.lease) == ownership_status::ok);
    CHECK(state.reclaim_calls == 1 && state.last.length == 100 && state.last.offset == 0);
    CHECK(ledger.counts().resources == 0 && ledger.counts().leases == 0);
    CHECK(ledger.release_lease(2, lease.lease) == ownership_status::stale_handle);
    CHECK(ledger.borrow(1, 2, resource.descriptor).status == ownership_status::stale_handle);

    const auto next = ledger.register_resource(1, 1, 100);
    CHECK(next.status == ownership_status::ok);
    CHECK(next.descriptor.generation == resource.descriptor.generation + 1);
    CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::stale_handle);
    range = next.descriptor;
    range.offset = 101;
    range.length = 0;
    CHECK(ledger.borrow(1, 2, range).status == ownership_status::invalid_argument);
    range.offset = 90;
    range.length = 11;
    CHECK(ledger.borrow(1, 2, range).status == ownership_status::invalid_argument);
    range.offset = std::numeric_limits<std::uint64_t>::max();
    range.length = 1;
    CHECK(ledger.borrow(1, 2, range).status == ownership_status::invalid_argument);
    range.offset = 100;
    range.length = 0;
    const auto empty = ledger.borrow(1, 2, range);
    CHECK(empty.status == ownership_status::ok);
    CHECK(empty.lease.generation == lease.lease.generation + 1);
    CHECK(ledger.release_lease(2, lease.lease) == ownership_status::stale_handle);
    CHECK(ledger.release_producer(1, next.descriptor) == ownership_status::ok);
    state.fail = true;
    CHECK(ledger.release_lease(2, empty.lease) == ownership_status::reclaim_failed);
    CHECK(ledger.counts().resources == 1 && ledger.counts().leases == 0);
    CHECK(ledger.counts().pending_reclaims == 1);
    CHECK(ledger.release_lease(2, empty.lease) == ownership_status::stale_handle);
    CHECK(ledger.register_resource(1, 1, 100).status == ownership_status::full);
    CHECK(ledger.retry_reclaim(2, next.descriptor) == ownership_status::permission_denied);
    CHECK(ledger.retry_reclaim(1, next.descriptor) == ownership_status::reclaim_failed);
    CHECK(ledger.counts().pending_reclaims == 1);
    state.fail = false;
    CHECK(ledger.retry_reclaim(1, next.descriptor) == ownership_status::ok);
    CHECK(ledger.counts().resources == 0 && ledger.counts().pending_reclaims == 0);
    CHECK(ledger.retry_reclaim(1, next.descriptor) == ownership_status::stale_handle);

    resource_entry broadcast_resources[1];
    lease_entry broadcast_leases[2];
    ownership_ledger broadcast(broadcast_resources, broadcast_leases, platform);
    const auto shared =
        broadcast.register_resource(1, 1, std::numeric_limits<std::uint64_t>::max());
    CHECK(shared.status == ownership_status::ok);
    auto tail = shared.descriptor;
    tail.offset = std::numeric_limits<std::uint64_t>::max() - 2;
    tail.length = 2;
    const auto first = broadcast.borrow(1, 2, tail);
    const auto second = broadcast.borrow(1, 3, tail);
    CHECK(first.status == ownership_status::ok && second.status == ownership_status::ok);
    CHECK(broadcast.borrow(1, 4, tail).status == ownership_status::full);
    CHECK(broadcast.counts().leases == 2);
    const auto before = state.reclaim_calls;
    CHECK(broadcast.release_producer(1, shared.descriptor) == ownership_status::ok);
    CHECK(broadcast.release_lease(3, second.lease) == ownership_status::ok);
    CHECK(state.reclaim_calls == before);
    CHECK(broadcast.counts().leases == 1);
    CHECK(broadcast.release_lease(2, first.lease) == ownership_status::ok);
    CHECK(state.reclaim_calls == before + 1);
    CHECK(broadcast.counts().resources == 0);

    resource_entry unborrowed_resources[1];
    ownership_ledger unborrowed(unborrowed_resources, {}, platform);
    const auto unborrowed_resource = unborrowed.register_resource(1, 1, 0);
    CHECK(unborrowed_resource.status == ownership_status::ok);
    CHECK(unborrowed.borrow(1, 2, unborrowed_resource.descriptor).status == ownership_status::full);
    state.fail = true;
    CHECK(unborrowed.release_producer(1, unborrowed_resource.descriptor) ==
          ownership_status::reclaim_failed);
    CHECK(unborrowed.counts().pending_reclaims == 1);
    state.fail = false;
    CHECK(unborrowed.retry_reclaim(1, unborrowed_resource.descriptor) == ownership_status::ok);
    CHECK(unborrowed.counts().resources == 0);

    // Authorization outcomes cannot masquerade as post-retirement reclamation
    // failure: cleanup callers rely on reclaim_failed meaning a reference ended.
    platform_state guarded_state;
    resource_entry guarded_resources[1];
    lease_entry guarded_leases[1];
    ownership_ledger guarded(guarded_resources, guarded_leases,
                             {&guarded_state, authorize, reclaim});
    guarded_state.authorization_result = ownership_status::reclaim_failed;
    CHECK(guarded.register_resource(1, 1, 16).status == ownership_status::permission_denied);
    CHECK(guarded.counts().resources == 0);
    guarded_state.authorization_result = ownership_status::ok;
    const auto guarded_resource = guarded.register_resource(1, 1, 16);
    CHECK(guarded_resource.status == ownership_status::ok);
    guarded_state.authorization_result = ownership_status::reclaim_failed;
    CHECK(guarded.borrow(1, 2, guarded_resource.descriptor).status ==
          ownership_status::permission_denied);
    CHECK(guarded.release_producer(1, guarded_resource.descriptor) ==
          ownership_status::permission_denied);
    CHECK(guarded.counts().producers == 1 && guarded.counts().leases == 0);
    guarded_state.authorization_result = ownership_status::ok;
    const auto guarded_lease = guarded.borrow(1, 2, guarded_resource.descriptor);
    CHECK(guarded_lease.status == ownership_status::ok);
    CHECK(guarded.release_producer(1, guarded_resource.descriptor) == ownership_status::ok);
    guarded_state.authorization_result = ownership_status::reclaim_failed;
    CHECK(guarded.release_lease(2, guarded_lease.lease) == ownership_status::permission_denied);
    CHECK(guarded.retry_reclaim(1, guarded_resource.descriptor) ==
          ownership_status::permission_denied);
    CHECK(guarded.counts().leases == 1 && guarded.counts().resources == 1);
    CHECK(guarded.counts().pending_reclaims == 0 && guarded_state.reclaim_calls == 0);
    guarded_state.authorization_result = ownership_status::ok;
    guarded_state.fail = true;
    CHECK(guarded.release_lease(2, guarded_lease.lease) == ownership_status::reclaim_failed);
    CHECK(guarded.counts().leases == 0 && guarded.counts().pending_reclaims == 1);
    CHECK(guarded_state.reclaim_calls == 1);
    guarded_state.authorization_result = ownership_status::reclaim_failed;
    CHECK(guarded.retry_reclaim(1, guarded_resource.descriptor) ==
          ownership_status::permission_denied);
    CHECK(guarded.counts().pending_reclaims == 1 && guarded_state.reclaim_calls == 1);
    guarded_state.authorization_result = ownership_status::ok;
    guarded_state.fail = false;
    CHECK(guarded.retry_reclaim(1, guarded_resource.descriptor) == ownership_status::ok);
    CHECK(guarded.counts().resources == 0 && guarded_state.reclaim_calls == 2);
    // Exclusive transfer rotates identity only after a quiescent, authorized
    // transition; every rejected precondition must precede the platform callback.
    platform_state transfer_state;
    resource_entry transfer_resources[1];
    lease_entry transfer_leases[1];
    ownership_ledger transfer(transfer_resources, transfer_leases,
                              {&transfer_state, authorize, reclaim});
    const auto original = transfer.register_resource(11, 11, 128);
    CHECK(original.status == ownership_status::ok);
    CHECK(transfer_state.mapped_owner == 11 && transfer_state.mapped_generation == 1);
    auto calls = transfer_state.authorization_calls;
    auto partial = original.descriptor;
    partial.offset = 1;
    --partial.length;
    CHECK(transfer.transfer_producer(11, 22, partial).status == ownership_status::invalid_argument);
    partial = original.descriptor;
    --partial.length;
    CHECK(transfer.transfer_producer(11, 22, partial).status == ownership_status::invalid_argument);
    CHECK(transfer_state.authorization_calls == calls);
    CHECK(transfer.counts().resources == 1 && transfer.counts().producers == 1);

    const auto held = transfer.borrow(11, 33, original.descriptor);
    CHECK(held.status == ownership_status::ok);
    calls = transfer_state.authorization_calls;
    CHECK(transfer.transfer_producer(11, 22, original.descriptor).status == ownership_status::busy);
    CHECK(transfer_state.authorization_calls == calls);
    CHECK(transfer.counts().leases == 1 && transfer_state.reclaim_calls == 0);
    CHECK(transfer.release_lease(33, held.lease) == ownership_status::ok);
    transfer_state.authorization_result = ownership_status::reclaim_failed;
    const auto denied = transfer.transfer_producer(11, 22, original.descriptor);
    CHECK(denied.status == ownership_status::permission_denied);
    CHECK(denied.descriptor.generation == 0);
    CHECK(transfer_state.mapped_owner == 11 && transfer_state.mapped_generation == 1);
    CHECK(transfer.counts().resources == 1 && transfer.counts().producers == 1);
    CHECK(transfer.counts().leases == 0 && transfer_state.reclaim_calls == 0);
    transfer_state.authorization_result = ownership_status::ok;
    const auto transferred = transfer.transfer_producer(11, 22, original.descriptor);
    CHECK(transferred.status == ownership_status::ok);
    CHECK(transferred.descriptor.index == original.descriptor.index);
    CHECK(transferred.descriptor.generation == original.descriptor.generation + 1);
    CHECK(transferred.descriptor.offset == 0 && transferred.descriptor.length == 128);
    CHECK(transfer_state.operation == ownership_operation::transfer_producer);
    CHECK(transfer_state.last_owner == 11 && transfer_state.last_borrower == 22);
    CHECK(transfer_state.candidate.generation == transferred.descriptor.generation);
    CHECK(transfer_state.candidate.index == transferred.descriptor.index);
    CHECK(transfer_state.candidate.offset == 0 && transfer_state.candidate.length == 128);
    CHECK(transfer_state.mapped_owner == 22 && transfer_state.mapped_generation == 2);
    CHECK(transfer.counts().resources == 1 && transfer.counts().producers == 1);
    CHECK(transfer.counts().leases == 0 && transfer_state.reclaim_calls == 0);
    calls = transfer_state.authorization_calls;
    CHECK(transfer.transfer_producer(11, 33, original.descriptor).status ==
          ownership_status::stale_handle);
    CHECK(transfer.release_producer(11, original.descriptor) == ownership_status::stale_handle);
    CHECK(transfer.borrow(11, 33, original.descriptor).status == ownership_status::stale_handle);
    CHECK(transfer_state.authorization_calls == calls);
    CHECK(transfer.transfer_producer(11, 33, transferred.descriptor).status ==
          ownership_status::permission_denied);
    CHECK(transfer.release_producer(11, transferred.descriptor) ==
          ownership_status::permission_denied);
    CHECK(transfer.borrow(11, 33, transferred.descriptor).status ==
          ownership_status::permission_denied);
    CHECK(transfer_state.mapped_owner == 22 && transfer_state.mapped_generation == 2);
    const auto new_lease = transfer.borrow(22, 33, transferred.descriptor);
    CHECK(new_lease.status == ownership_status::ok);
    CHECK(transfer.release_producer(22, transferred.descriptor) == ownership_status::ok);
    calls = transfer_state.authorization_calls;
    CHECK(transfer.transfer_producer(22, 44, transferred.descriptor).status ==
          ownership_status::producer_released);
    CHECK(transfer_state.authorization_calls == calls);
    CHECK(transfer.counts().leases == 1 && transfer_state.reclaim_calls == 0);
    transfer_state.fail = true;
    CHECK(transfer.release_lease(33, new_lease.lease) == ownership_status::reclaim_failed);
    CHECK(transfer.counts().pending_reclaims == 1);
    calls = transfer_state.authorization_calls;
    CHECK(transfer.transfer_producer(22, 44, transferred.descriptor).status ==
          ownership_status::producer_released);
    CHECK(transfer_state.authorization_calls == calls);
    CHECK(transfer_state.reclaim_calls == 1 && transfer.counts().pending_reclaims == 1);
    transfer_state.fail = false;
    CHECK(transfer.retry_reclaim(22, transferred.descriptor) == ownership_status::ok);
    CHECK(transfer_state.last.generation == transferred.descriptor.generation);
    CHECK(transfer_state.reclaim_calls == 2 && transfer.counts().resources == 0);
    CHECK(transfer.transfer_producer(22, 44, transferred.descriptor).status ==
          ownership_status::stale_handle);
    CHECK(invalid.transfer_producer(1, 2, {}).status == ownership_status::invalid_argument);

    platform_state retired_state;
    resource_entry retired_resources[1];
    lease_entry retired_leases[2];
    ownership_ledger retired_ledger(retired_resources, retired_leases,
                                    {&retired_state, authorize, reclaim});
    const auto retired_resource = retired_ledger.register_resource(1, 1, 64);
    CHECK(retired_resource.status == ownership_status::ok);
    const auto dead = retired_ledger.borrow(1, 2, retired_resource.descriptor);
    const auto live = retired_ledger.borrow(1, 3, retired_resource.descriptor);
    CHECK(dead.status == ownership_status::ok && live.status == ownership_status::ok);
    CHECK(retired_ledger.release_producer(1, retired_resource.descriptor) == ownership_status::ok);
    const auto retirement = retired_ledger.retire_borrower(1, 2);
    CHECK(retirement.status == ownership_status::ok && retirement.retired == 1);
    CHECK(retired_ledger.counts().leases == 1 && retired_state.reclaim_calls == 0);
    CHECK(retired_ledger.release_lease(2, dead.lease) == ownership_status::stale_handle);
    CHECK(retired_ledger.release_lease(3, live.lease) == ownership_status::ok);
    CHECK(retired_ledger.counts().resources == 0 && retired_state.reclaim_calls == 1);
    CHECK(invalid.retire_borrower(1, 2).status == ownership_status::invalid_argument);

    struct partial_policy
    {
        platform_state platform;
        bool deny_second{true};
    } partial_policy_state;
    resource_entry partial_resources[2];
    lease_entry partial_leases[2];
    ownership_ledger partial_ledger(
        partial_resources, partial_leases,
        {&partial_policy_state,
         [](void* context, std::uint64_t caller, std::uint64_t owner, std::uint64_t borrower,
            buffer_descriptor descriptor, ownership_operation operation) noexcept
         {
             auto& policy = *static_cast<partial_policy*>(context);
             if (operation == ownership_operation::retire_borrower && descriptor.index == 1 &&
                 policy.deny_second)
                 return ownership_status::reclaim_failed;
             return authorize(&policy.platform, caller, owner, borrower, descriptor, operation);
         },
         [](void* context, buffer_descriptor descriptor) noexcept
         { return reclaim(&static_cast<partial_policy*>(context)->platform, descriptor); }});
    const auto partial_first = partial_ledger.register_resource(1, 1, 10);
    const auto partial_second = partial_ledger.register_resource(1, 1, 20);
    CHECK(partial_first.status == ownership_status::ok &&
          partial_second.status == ownership_status::ok);
    CHECK(partial_ledger.borrow(1, 2, partial_first.descriptor).status == ownership_status::ok);
    CHECK(partial_ledger.borrow(1, 2, partial_second.descriptor).status == ownership_status::ok);
    CHECK(partial_ledger.release_producer(1, partial_first.descriptor) == ownership_status::ok);
    CHECK(partial_ledger.release_producer(1, partial_second.descriptor) == ownership_status::ok);
    const auto partial_retired = partial_ledger.retire_borrower(1, 2);
    CHECK(partial_retired.status == ownership_status::permission_denied);
    CHECK(partial_retired.matched == 2 && partial_retired.retired == 1 &&
          partial_retired.denied == 1);
    CHECK(partial_retired.reclaim_failures == 0 && partial_ledger.counts().leases == 1);
    partial_policy_state.deny_second = false;
    CHECK(partial_ledger.retire_borrower(1, 2).retired == 1);
    CHECK(partial_ledger.counts().resources == 0 &&
          partial_policy_state.platform.reclaim_calls == 2);

    std::printf("ownership checks passed; resource=%zu lease=%zu ledger=%zu bytes\n",
                sizeof(resource_entry), sizeof(lease_entry), sizeof(ownership_ledger));
}

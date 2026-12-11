// SPDX-License-Identifier: MIT
#include "aether/core/channel.hpp"
#include "aether/core/endpoints.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
using aether::core::endpoint_handle;
using aether::core::endpoint_operation;
using aether::core::endpoint_status;

void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Endpoint check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

struct platform_state
{
    std::size_t authorization_calls{};
    std::size_t notification_calls{};
    bool fail_notification{};
    endpoint_handle last_signal{};
    endpoint_operation last_operation{};
};

endpoint_status authorize(void* context, std::uint64_t caller, std::uint64_t owner,
                          endpoint_operation operation) noexcept
{
    auto& state = *static_cast<platform_state*>(context);
    ++state.authorization_calls;
    state.last_operation = operation;
    return caller == owner ? endpoint_status::ok : endpoint_status::permission_denied;
}

endpoint_status deliver(void* context, endpoint_handle endpoint) noexcept
{
    auto& state = *static_cast<platform_state*>(context);
    ++state.notification_calls;
    state.last_signal = endpoint;
    return state.fail_notification ? endpoint_status::notification_failed : endpoint_status::ok;
}
} // namespace

int main()
{
    using aether::core::endpoint_entry;
    using aether::core::endpoint_platform;
    using aether::core::endpoint_registry;
    platform_state state;
    const endpoint_platform platform{&state, authorize, deliver};
    endpoint_registry empty({}, platform);
    CHECK(empty.capacity() == 0);
    CHECK(empty.register_endpoint(1, 1).status == endpoint_status::invalid_argument);
    CHECK(empty.notify(1, {}) == endpoint_status::invalid_argument);
    endpoint_entry missing_slots[1];
    endpoint_registry missing(missing_slots, {});
    CHECK(missing.register_endpoint(1, 1).status == endpoint_status::invalid_argument);
    CHECK(state.authorization_calls == 0);

    endpoint_entry slots[1];
    endpoint_registry registry(slots, platform);
    CHECK(registry.capacity() == 1);
    CHECK(registry.register_endpoint(2, 1).status == endpoint_status::permission_denied);
    const auto registration = registry.register_endpoint(1, 1);
    CHECK(registration.status == endpoint_status::ok);
    const endpoint_handle handle = registration.handle;
    CHECK(handle.index == 0 && handle.generation == 1);
    CHECK(registry.register_endpoint(1, 1).status == endpoint_status::full);
    CHECK(!registry.readiness(1, handle).ready);
    CHECK(registry.notify(2, handle) == endpoint_status::permission_denied);
    CHECK(!registry.readiness(1, handle).ready);
    CHECK(state.notification_calls == 0);

    CHECK(registry.notify(1, handle) == endpoint_status::ok);
    CHECK(state.last_operation == endpoint_operation::notify);
    CHECK(state.notification_calls == 1);
    CHECK(state.last_signal.index == handle.index);
    CHECK(state.last_signal.generation == handle.generation);
    CHECK(registry.readiness(1, handle).ready);
    CHECK(registry.notify(1, handle) == endpoint_status::ok);
    CHECK(state.notification_calls == 1);
    CHECK(registry.acknowledge(2, handle) == endpoint_status::permission_denied);
    CHECK(registry.unregister_endpoint(2, handle) == endpoint_status::permission_denied);
    CHECK(registry.readiness(2, handle).status == endpoint_status::permission_denied);
    CHECK(registry.readiness(1, handle).ready);
    CHECK(registry.acknowledge(1, handle) == endpoint_status::ok);
    CHECK(state.last_operation == endpoint_operation::acknowledge);
    CHECK(!registry.readiness(1, handle).ready);

    // Failed native delivery preserves readiness and remains retryable.
    state.fail_notification = true;
    CHECK(registry.notify(1, handle) == endpoint_status::notification_failed);
    CHECK(state.notification_calls == 2);
    CHECK(registry.readiness(1, handle).ready);
    CHECK(registry.notify(1, handle) == endpoint_status::notification_failed);
    CHECK(state.notification_calls == 3);
    state.fail_notification = false;
    CHECK(registry.notify(1, handle) == endpoint_status::ok);
    CHECK(state.notification_calls == 4);
    CHECK(registry.notify(1, handle) == endpoint_status::ok);
    CHECK(state.notification_calls == 4);
    CHECK(registry.readiness(1, handle).ready);

    CHECK(registry.unregister_endpoint(1, handle) == endpoint_status::ok);
    const std::size_t before_stale = state.authorization_calls;
    CHECK(registry.notify(1, handle) == endpoint_status::stale_handle);
    CHECK(registry.acknowledge(1, handle) == endpoint_status::stale_handle);
    CHECK(registry.readiness(1, handle).status == endpoint_status::stale_handle);
    CHECK(registry.unregister_endpoint(1, handle) == endpoint_status::stale_handle);
    CHECK(registry.notify(1, {std::numeric_limits<std::size_t>::max(), 1}) ==
          endpoint_status::stale_handle);
    CHECK(registry.notify(1, {0, 0}) == endpoint_status::stale_handle);
    CHECK(state.authorization_calls == before_stale);
    const auto replacement = registry.register_endpoint(3, 3);
    CHECK(replacement.status == endpoint_status::ok);
    CHECK(replacement.handle.index == handle.index);
    CHECK(replacement.handle.generation == handle.generation + 1);
    CHECK(!registry.readiness(3, replacement.handle).ready);
    CHECK(registry.notify(1, handle) == endpoint_status::stale_handle);
    CHECK(registry.notify(1, replacement.handle) == endpoint_status::permission_denied);
    CHECK(registry.notify(3, replacement.handle) == endpoint_status::ok);

    // Handle fields are local identities. The same fields can intentionally
    // name different endpoints in two independent registries.
    endpoint_entry other_slots[1];
    platform_state other_state;
    endpoint_registry other(other_slots, {&other_state, authorize, deliver});
    const auto other_registration = other.register_endpoint(9, 9);
    CHECK(other_registration.status == endpoint_status::ok);
    CHECK(other_registration.handle.index == handle.index);
    CHECK(other_registration.handle.generation == handle.generation);
    CHECK(other.notify(1, handle) == endpoint_status::permission_denied);
    CHECK(other.notify(9, handle) == endpoint_status::ok);
    CHECK(other_state.notification_calls == 1);
    CHECK(registry.readiness(3, replacement.handle).ready);
    CHECK(other.unregister_endpoint(9, other_registration.handle) == endpoint_status::ok);
    // Acknowledge before draining so later publication obtains a fresh signal.
    aether::core::message_slot queue_slots[2];
    aether::core::channel queue(queue_slots);
    CHECK(registry.acknowledge(3, replacement.handle) == endpoint_status::ok);
    const std::uint8_t first[] = {11};
    const std::uint8_t second[] = {22};
    CHECK(queue.send(1, 7, first) == aether::core::error::ok);
    CHECK(registry.notify(3, replacement.handle) == endpoint_status::ok);
    const auto before_drain = state.notification_calls;
    CHECK(registry.acknowledge(3, replacement.handle) == endpoint_status::ok);
    std::uint8_t value[1]{};
    CHECK(queue.receive(1, value).status == aether::core::error::ok);
    CHECK(value[0] == 11);
    CHECK(queue.send(1, 7, second) == aether::core::error::ok);
    CHECK(registry.notify(3, replacement.handle) == endpoint_status::ok);
    CHECK(state.notification_calls == before_drain + 1);
    CHECK(registry.readiness(3, replacement.handle).ready);
    CHECK(queue.pending() == 1);
    CHECK(registry.acknowledge(3, replacement.handle) == endpoint_status::ok);
    CHECK(queue.receive(1, value).status == aether::core::error::ok);
    CHECK(value[0] == 22);
    CHECK(queue.receive(1, value).status == aether::core::error::empty);
    CHECK(!registry.readiness(3, replacement.handle).ready);
    CHECK(registry.unregister_endpoint(3, replacement.handle) == endpoint_status::ok);
    std::printf("endpoint tests passed; entry=%zu bytes, registry=%zu bytes\n",
                sizeof(endpoint_entry), sizeof(endpoint_registry));
}

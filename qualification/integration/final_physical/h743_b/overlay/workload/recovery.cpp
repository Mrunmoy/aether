// SPDX-License-Identifier: MIT
#include "recovery.hpp"

#include "aether/core/rpc.hpp"

#include <cstddef>
#include <new>
namespace aether::qualification::h743
{
namespace
{
struct recovery_storage
{
    core::message_slot slots[4];
    core::channel requests{slots};
    core::pending_request entries[4];
    alignas(core::rpc_tracker) std::byte tracker[sizeof(core::rpc_tracker)];
};
alignas(recovery_storage) std::byte backing[sizeof(recovery_storage)];
} // namespace
recovery_counts verify_recovery() noexcept
{
    using namespace core;
    recovery_counts count;
#define REQUIRE(condition)                                                                         \
    do                                                                                             \
    {                                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            count.fault_line = __LINE__;                                                           \
            return count;                                                                          \
        }                                                                                          \
    } while (false)
    auto* state = new (backing) recovery_storage;
    auto* tracker = new (state->tracker) rpc_tracker(state->requests, state->entries);
    request_key keys[4];
    const std::uint8_t payload[1]{0xA7};
    for (unsigned i = 0; i < 4; ++i)
    {
        const auto request = tracker->submit(77, payload, {i == 2, 10});
        REQUIRE(request.status == rpc_status::ok);
        keys[i] = request.key;
        ++count.accepted;
    }
    REQUIRE(tracker->accept_response(keys[0], 77, 17, payload) == rpc_status::ok);
    REQUIRE(tracker->cancel(keys[1]) == rpc_status::ok);
    REQUIRE(tracker->expire(10) == rpc_status::ok);
    tracker->transport_failed();
    tracker->shutdown();
    REQUIRE(tracker->submit(77, payload).status == rpc_status::stopped);
    const rpc_state expected[]{rpc_state::responded, rpc_state::cancelled, rpc_state::timed_out,
                               rpc_state::transport_failure};
    for (unsigned i = 0; i < 4; ++i)
    {
        REQUIRE(tracker->poll(keys[i]).state == expected[i]);
        std::uint8_t output[1]{};
        const auto result = tracker->take(keys[i], output);
        REQUIRE(result.status == rpc_status::ok && result.state == expected[i]);
        if (i == 0)
        {
            REQUIRE(result.remote_status == 17 && result.size == 1 && output[0] == payload[0]);
            ++count.replied;
        }
        else if (i == 1)
            ++count.cancelled;
        else if (i == 2)
            ++count.expired;
        else
            ++count.transport_failed;
        ++count.collected;
        REQUIRE(tracker->take(keys[i], output).status == rpc_status::unknown_request);
        ++count.duplicate_takes_rejected;
    }
    std::uint8_t bytes[k_inline_capacity];
    for (unsigned i = 0; i < 4; ++i)
    {
        const auto request = state->requests.receive(1, bytes);
        REQUIRE(request.status == error::ok);
        const auto decoded = decode_request({bytes, request.size});
        REQUIRE(decoded.status == rpc_status::ok && decoded.key.id == keys[i].id &&
                decoded.key.generation == 1);
        ++count.requests_drained;
    }
    REQUIRE(state->requests.pending() == 0);
    REQUIRE(state->requests.close(1) == error::ok);
    tracker->~rpc_tracker();
    REQUIRE(state->requests.reopen() == error::ok && state->requests.generation() == 2);
    tracker = new (state->tracker) rpc_tracker(state->requests, state->entries);
    const auto fresh = tracker->submit(77, payload);
    REQUIRE(fresh.status == rpc_status::ok && fresh.key.generation == 2 &&
            fresh.key.id == keys[0].id);
    ++count.accepted;
    REQUIRE(tracker->accept_response(keys[0], 77, 17, payload) == rpc_status::stale_generation);
    ++count.stale_responses_rejected;
    REQUIRE(tracker->poll(fresh.key).status == rpc_status::pending);
    REQUIRE(tracker->accept_response(fresh.key, 77, 19, payload) == rpc_status::ok);
    const auto result = tracker->take(fresh.key, bytes);
    REQUIRE(result.status == rpc_status::ok && result.state == rpc_state::responded &&
            result.remote_status == 19 && result.size == 1 && bytes[0] == payload[0]);
    ++count.replied;
    ++count.collected;
    REQUIRE(tracker->take(fresh.key, bytes).status == rpc_status::unknown_request);
    ++count.duplicate_takes_rejected;
    REQUIRE(state->requests.receive(2, bytes).status == error::ok);
    ++count.requests_drained;
    REQUIRE(state->requests.pending() == 0);
    tracker->shutdown();
    REQUIRE(state->requests.close(2) == error::ok);
    count.generations = static_cast<std::uint32_t>(state->requests.generation());
    tracker->~rpc_tracker();
    state->~recovery_storage();
#undef REQUIRE
    return count;
}
} // namespace aether::qualification::h743

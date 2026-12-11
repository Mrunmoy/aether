// SPDX-License-Identifier: MIT
#include "aether/adapters/blocking_rpc.hpp"

#include <cstdio>
#include <cstdlib>

namespace
{
using namespace aether::core;
using namespace aether::adapters;
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "Blocking RPC failure at %d\n", line);
        std::abort();
    }
}
#define CHECK(x) check((x), __LINE__)
enum class action
{
    respond,
    timeout,
    cancel,
    fail,
    regress,
    recursive
};
struct driver_state
{
    channel* requests{};
    rpc_tracker* tracker{};
    blocking_rpc* adapter{};
    std::uint64_t tick{1};
    bool permitted{true};
    action next{action::respond};
    unsigned steps{};
};
bool permitted(void* pointer) noexcept
{
    return static_cast<driver_state*>(pointer)->permitted;
}
std::uint64_t clock(void* pointer) noexcept
{
    return static_cast<driver_state*>(pointer)->tick;
}
wait_result step(void* pointer, std::uint64_t deadline) noexcept
{
    auto& state = *static_cast<driver_state*>(pointer);
    ++state.steps;
    std::uint8_t bytes[64];
    const auto received = state.requests->receive(state.requests->generation(), bytes);
    CHECK(received.status == error::ok);
    const auto request = decode_request({bytes, received.size});
    CHECK(request.status == rpc_status::ok);
    if (state.next == action::timeout)
    {
        state.tick = deadline;
        return wait_result::progressed;
    }
    if (state.next == action::cancel)
        return wait_result::cancelled;
    if (state.next == action::fail)
        return wait_result::transport_failed;
    if (state.next == action::regress)
    {
        state.tick = 0;
        return wait_result::progressed;
    }
    if (state.next == action::recursive)
    {
        CHECK(state.adapter->call(7, {}, deadline, {}).status == blocking_status::would_deadlock);
        CHECK(state.requests->pending() == 0);
    }
    const std::uint8_t response[2]{12, 34};
    CHECK(state.tracker->accept_response(request.key, received.contract_id, 0, response) ==
          rpc_status::ok);
    return wait_result::progressed;
}
void exercise(action next, rpc_state expected)
{
    message_slot slots[1];
    channel requests(slots);
    pending_request pending[2];
    rpc_tracker tracker(requests, pending);
    driver_state state{&requests, &tracker, nullptr, 1, true, next};
    blocking_rpc adapter(tracker, {&state, permitted, clock, step});
    state.adapter = &adapter;
    std::uint8_t response[2]{};
    const auto result = adapter.call(7, {}, 10, response);
    CHECK(result.status ==
          (next == action::regress ? blocking_status::driver_error : blocking_status::ok));
    CHECK(result.completion.status == rpc_status::ok && result.completion.state == expected);
    CHECK(tracker.poll(result.key).status == rpc_status::unknown_request);
    CHECK(state.steps == 1);
    if (expected == rpc_state::responded)
        CHECK(response[0] == 12 && response[1] == 34);
}
} // namespace
int main()
{
    exercise(action::respond, rpc_state::responded);
    exercise(action::recursive, rpc_state::responded);
    exercise(action::timeout, rpc_state::timed_out);
    exercise(action::cancel, rpc_state::cancelled);
    exercise(action::fail, rpc_state::transport_failure);
    exercise(action::regress, rpc_state::cancelled);
    message_slot slots[1];
    channel requests(slots);
    pending_request pending[1];
    rpc_tracker tracker(requests, pending);
    driver_state state{&requests, &tracker};
    blocking_rpc adapter(tracker, {&state, permitted, clock, step});
    blocking_rpc invalid(tracker, {});
    CHECK(invalid.call(7, {}, 10, {}).status == blocking_status::invalid_argument);
    state.permitted = false;
    CHECK(adapter.call(7, {}, 10, {}).status == blocking_status::would_deadlock);
    state.permitted = true;
    CHECK(adapter.call(7, {}, 1, {}).status == blocking_status::deadline_expired);
    CHECK(state.steps == 0 && requests.pending() == 0);
    const auto retained = adapter.call(7, {}, 10, {});
    CHECK(retained.status == blocking_status::completion_retained);
    CHECK(retained.completion.status == rpc_status::insufficient_capacity);
    CHECK(tracker.poll(retained.key).state == rpc_state::responded);
    CHECK(adapter.call(7, {}, 10, {}).status == blocking_status::submission_rejected);
    CHECK(state.steps == 1 && requests.pending() == 0);
    std::uint8_t output[2];
    CHECK(tracker.take(retained.key, output).status == rpc_status::ok);
    std::puts("Optional synchronous RPC rejection, deadlines, terminal accounting and retained "
              "output passed");
}

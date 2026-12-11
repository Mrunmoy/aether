// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"

#include "check.hpp"
#ifdef AETHER_EXAMPLE_BLOCKING
#include "aether/adapters/blocking_rpc.hpp"
#endif
using namespace aether::core;
struct service
{
    channel& requests;
    rpc_tracker& tracker;
    void step()
    {
        std::uint8_t frame[64];
        const auto received = requests.receive(requests.generation(), frame);
        REQUIRE(received.status == error::ok);
        const auto request = decode_request({frame, received.size});
        REQUIRE(request.status == rpc_status::ok);
        const std::uint8_t reply[]{42};
        const auto status = tracker.accept_response(request.key, received.contract_id, 0, reply);
        REQUIRE(status == rpc_status::ok || status == rpc_status::late_response);
    }
};
int main()
{
    message_slot outgoing[3];
    channel requests(outgoing);
    pending_request pending[3];
    rpc_tracker tracker(requests, pending);
    service server{requests, tracker};
    const auto normal = tracker.submit(20, {});
    const auto cancelled = tracker.submit(20, {});
    const auto expired = tracker.submit(20, {}, {true, 10});
    REQUIRE(normal.status == rpc_status::ok && cancelled.status == rpc_status::ok &&
            expired.status == rpc_status::ok);
    REQUIRE(tracker.cancel(cancelled.key) == rpc_status::ok);
    REQUIRE(tracker.expire(10) == rpc_status::ok); // Application monotonic ticks.
    for (unsigned n = 0; n < 3; ++n)
        server.step();
    // Cancellation/timeout do not retract requests or undo remote side effects.
    std::uint8_t response[1];
    const auto success = tracker.take(normal.key, response);
    REQUIRE(success.status == rpc_status::ok && success.state == rpc_state::responded &&
            response[0] == 42);
    const auto cancellation = tracker.take(cancelled.key, response);
    const auto timeout = tracker.take(expired.key, response);
    REQUIRE(cancellation.status == rpc_status::ok && cancellation.state == rpc_state::cancelled);
    REQUIRE(timeout.status == rpc_status::ok && timeout.state == rpc_state::timed_out);
#ifdef AETHER_EXAMPLE_BLOCKING
    // Optional convenience: this driver performs one bounded local service step.
    // Replace with a deadline-bounded platform wait/dispatch outside callbacks.
    using namespace aether::adapters;
    blocking_rpc blocking(tracker, {&server, [](void*) noexcept { return true; },
                                    [](void*) noexcept -> std::uint64_t { return 10; },
                                    [](void* context, std::uint64_t) noexcept
                                    {
                                        static_cast<service*>(context)->step();
                                        return wait_result::progressed;
                                    }});
    const auto result = blocking.call(20, {}, 20, response);
    REQUIRE(result.status == blocking_status::ok &&
            result.completion.state == rpc_state::responded);
    REQUIRE(response[0] == 42);
#endif
    tracker.shutdown();
    REQUIRE(requests.pending() == 0 && requests.close(requests.generation()) == error::ok);
    std::puts("rpc: response, cancellation, timeout and explicit collection complete");
}

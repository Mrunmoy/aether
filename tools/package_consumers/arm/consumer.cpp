// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"
extern "C" int c_sdk_check(void);
#define CHECK(test)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(test))                                                                               \
            return __LINE__;                                                                       \
    } while (0)
extern "C" int sdk_check(void)
{
    using namespace aether::core;
    CHECK(c_sdk_check() == 0);
    message_slot slots[1];
    channel requests(slots);
    pending_request entries[1];
    rpc_tracker tracker(requests, entries);
    const std::uint8_t payload[]{42};
    const auto submitted = tracker.submit(19, payload);
    CHECK(submitted.status == rpc_status::ok);
    std::uint8_t frame[64];
    const auto received = requests.receive(requests.generation(), frame);
    CHECK(received.status == error::ok && received.contract_id == 19);
    const auto request = decode_request({frame, received.size});
    CHECK(request.status == rpc_status::ok && request.payload.size() == 1 &&
          request.payload[0] == 42);
    CHECK(tracker.accept_response(request.key, 19, 0, request.payload) == rpc_status::ok);
    const auto result = tracker.take(submitted.key, frame);
    CHECK(result.status == rpc_status::ok && result.state == rpc_state::responded &&
          frame[0] == 42);
    tracker.shutdown();
    CHECK(requests.pending() == 0 && requests.close(requests.generation()) == error::ok);
    return 0;
}

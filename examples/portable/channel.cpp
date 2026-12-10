// SPDX-License-Identifier: MIT
#include "aether/core/channel.hpp"

#include "aether/core/endpoints.hpp"
#include "check.hpp"
using namespace aether::core;
struct readiness
{
    unsigned signals{};
};
int main()
{
    // Single caller serializes all operations. This callback models a doorbell;
    // a real platform supplies its native readiness primitive and authentication.
    readiness state;
    endpoint_entry entries[1];
    endpoint_registry endpoints(
        entries,
        {&state, [](void*, std::uint64_t caller, std::uint64_t owner, endpoint_operation) noexcept
         { return caller == owner ? endpoint_status::ok : endpoint_status::permission_denied; },
         [](void* context, endpoint_handle) noexcept
         {
             ++static_cast<readiness*>(context)->signals;
             return endpoint_status::ok;
         }});
    const auto endpoint = endpoints.register_endpoint(1, 1);
    REQUIRE(endpoint.status == endpoint_status::ok);
    message_slot storage[2];
    channel messages(storage);
    const auto generation = messages.generation();
    const std::uint8_t sample[]{23};
    for (unsigned n = 0; n < 2; ++n)
    {
        REQUIRE(messages.send(generation, 10, sample) == error::ok);
        REQUIRE(endpoints.notify(1, endpoint.handle) == endpoint_status::ok);
    }
    REQUIRE(messages.send(generation, 10, sample) == error::full);
    REQUIRE(state.signals == 1); // Coalesced payload-free readiness.
    const auto ready = endpoints.readiness(1, endpoint.handle);
    REQUIRE(ready.status == endpoint_status::ok && ready.ready);
    REQUIRE(endpoints.acknowledge(1, endpoint.handle) == endpoint_status::ok);
    unsigned received = 0;
    for (;;)
    {
        std::uint8_t output[1];
        const auto result = messages.receive(generation, output);
        if (result.status == error::empty)
            break;
        REQUIRE(result.status == error::ok && result.contract_id == 10 && output[0] == 23);
        ++received;
    }
    REQUIRE(received == 2);
    REQUIRE(messages.close(generation) == error::ok);
    REQUIRE(endpoints.unregister_endpoint(1, endpoint.handle) == endpoint_status::ok);
    std::puts("channel: two messages, one readiness signal, clean shutdown");
}

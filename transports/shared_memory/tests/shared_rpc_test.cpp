// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"
#include "aether/transports/shared_sender.hpp"

#include <cstdio>
#include <cstdlib>

namespace
{
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Shared RPC check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
} // namespace

int main()
{
    using namespace aether::core;
    using namespace aether::transports;
    alignas(k_shared_alignment) std::byte request_region[1024];
    alignas(k_shared_alignment) std::byte response_region[1024];
    CHECK(initialize_shared_region(request_region, 1, 12) == shared_status::ok);
    CHECK(initialize_shared_region(response_region, 1, 34) == shared_status::ok);
    shared_channel requests;
    shared_channel responses;
    CHECK(requests.attach(request_region, 12) == shared_status::ok);
    CHECK(responses.attach(response_region, 34) == shared_status::ok);
    pending_request entries[2];
    rpc_tracker client(as_sender(requests), entries);
    const std::uint8_t payload[]{7, 8, 9};
    const auto first = client.submit(17, payload);
    CHECK(first.status == rpc_status::ok);
    const auto full = client.submit(17, payload);
    CHECK(full.status == rpc_status::transport_rejected);
    CHECK(full.transport_status == error::full);
    std::uint8_t frame[64];
    const auto received = requests.receive(frame);
    CHECK(received.status == shared_status::ok);
    const auto request = decode_request({frame, received.size});
    CHECK(request.status == rpc_status::ok && request.payload.size() == 3);
    CHECK(send_response(as_sender(responses), 34, received.contract_id, request.key, 0,
                        request.payload) == error::ok);
    const auto response = responses.receive(frame);
    CHECK(response.status == shared_status::ok);
    CHECK(client.accept_response(response.contract_id, {frame, response.size}) == rpc_status::ok);
    std::uint8_t result[3];
    const auto completion = client.take(first.key, result);
    CHECK(completion.status == rpc_status::ok && completion.state == rpc_state::responded);
    for (unsigned i = 0; i < 3; ++i)
    {
        CHECK(result[i] == payload[i]);
    }
    CHECK(requests.shutdown() == shared_status::ok);
    CHECK(client.submit(17, {}).transport_status == error::closed);
    client.shutdown();
    std::puts("Shared-memory RPC adapter passed without a local staging channel");
}

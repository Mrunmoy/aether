// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"

#include <cstdio>
#include <cstdlib>

namespace
{
using namespace aether::core;
void check(bool ok, int line)
{
    if (!ok)
    {
        std::fprintf(stderr, "capability boundary check line %d\n", line);
        std::abort();
    }
}
#define CHECK(x) check((x), __LINE__)
// Host contract fixture only. The channel represents an OS-owned endpoint's
// bounded storage, not an additional queue in the sender adapter.
struct kernel_endpoint
{
    message_slot storage[1];
    channel queue{storage};
    bool granted{true};
    std::size_t accepted{}, denied{};
};
struct capability_binding
{
    kernel_endpoint& endpoint;
    std::uint64_t generation;
    std::uint32_t allowed_contract;
    static std::uint64_t identity(void* context) noexcept
    {
        return static_cast<capability_binding*>(context)->generation;
    }
    static error publish(void* context, std::uint64_t generation, std::uint32_t contract,
                         std::span<const std::uint8_t> bytes) noexcept
    {
        auto& binding = *static_cast<capability_binding*>(context);
        // A real syscall validates the calling task's capability in the kernel,
        // copies/checks user memory safely, and commits all bytes or none.
        if (!binding.endpoint.granted || contract != binding.allowed_contract)
        {
            ++binding.endpoint.denied;
            return error::transport_failure;
        }
        const auto result = binding.endpoint.queue.send(generation, contract, bytes);
        if (result == error::ok)
            ++binding.endpoint.accepted;
        return result;
    }
    message_sender sender() noexcept
    {
        return {this, identity, publish};
    }
};
} // namespace
int main()
{
    kernel_endpoint requests, responses;
    capability_binding client_capability{requests, 1, 42};
    capability_binding server_capability{responses, 1, 42};
    pending_request entries[2];
    rpc_tracker client(client_capability.sender(), entries);
    const std::uint8_t request[]{3, 4};
    const auto first = client.submit(42, request, {true, 100});
    CHECK(first.status == rpc_status::ok);
    const auto full = client.submit(42, request);
    CHECK(full.status == rpc_status::transport_rejected && full.transport_status == error::full);
    const auto denied = client.submit(43, request);
    CHECK(denied.status == rpc_status::transport_rejected && requests.denied == 1);
    std::uint8_t scratch[64]{};
    const auto received = requests.queue.receive(1, scratch);
    CHECK(received.status == error::ok);
    const auto decoded = decode_request({scratch, received.size});
    CHECK(decoded.status == rpc_status::ok && decoded.payload.size() == 2);
    const std::uint8_t sum[]{static_cast<std::uint8_t>(decoded.payload[0] + decoded.payload[1])};
    CHECK(send_response(server_capability.sender(), 1, received.contract_id, decoded.key, 0, sum) ==
          error::ok);
    const auto reply = responses.queue.receive(1, scratch);
    CHECK(reply.status == error::ok);
    CHECK(client.accept_response(reply.contract_id, {scratch, reply.size}) == rpc_status::ok);
    std::uint8_t result[1]{};
    CHECK(client.take(first.key, result).state == rpc_state::responded && result[0] == 7);
    // Revocation is serialized with publication by the platform, not inferred
    // from a user-provided integer. No accepted request exists after this failure.
    requests.granted = false;
    CHECK(client.submit(42, request).status == rpc_status::transport_rejected);
    CHECK(requests.accepted == 1 && requests.queue.pending() == 0);
    CHECK(requests.queue.close(1) == error::ok && requests.queue.reopen() == error::ok);
    requests.granted = true;
    CHECK(client_capability.sender().send(1, 42, request) == error::stale_generation);
    client.transport_failed();
    std::puts("Elysium-style host capability contract passed; no Elysium kernel executed");
}

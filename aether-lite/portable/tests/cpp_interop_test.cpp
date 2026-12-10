// SPDX-License-Identifier: MIT
#include "aether/core/stream_rpc.hpp"
#include "aether/lite.h"
#include "aether/negotiation.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace aether::core;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "C/C++ service interoperability check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

std::uint32_t handle(void* context, aether_wire_kind kind, const std::uint8_t* request,
                     std::size_t size, std::uint8_t* response, std::size_t capacity,
                     std::size_t* response_size)
{
    ++*static_cast<unsigned*>(context);
    CHECK(kind == AETHER_WIRE_REQUEST && size <= capacity);
    for (std::size_t i = 0; i < size; ++i)
    {
        response[i] = request[i] ^ 0x5a;
    }
    *response_size = size;
    return 123;
}

void transmit_request(stream_rpc_bridge& host, aether_lite_context& firmware)
{
    while (!host.tx_view().empty())
    {
        const auto pending = host.tx_view();
        const auto fed = aether_lite_feed(&firmware, pending.data(), pending.size(), 1, 1);
        CHECK(fed.consumed == 1);
        CHECK(fed.status == (pending.size() == 1 ? AETHER_LITE_BACKPRESSURE : AETHER_LITE_OK));
        CHECK(host.tx_consume(fed.consumed) == error::ok);
    }
}

void receive_response(stream_rpc_bridge& host, rpc_tracker& tracker, aether_lite_context& firmware)
{
    std::size_t completed = 0;
    while (true)
    {
        const auto pending = aether_lite_tx_view(&firmware);
        CHECK(pending.status == AETHER_LITE_OK);
        if (pending.size == 0)
        {
            break;
        }
        const auto chunk = std::min<std::size_t>(3, pending.size);
        const auto received = host.feed(tracker, {pending.data, chunk}, chunk, 1);
        CHECK(received.status == stream_rpc_status::ok && received.consumed == chunk);
        completed += received.counts.completed;
        CHECK(aether_lite_tx_consume(&firmware, received.consumed) == AETHER_LITE_OK);
    }
    CHECK(completed == 1);
}

void check_completion(rpc_tracker& tracker, request_key key, std::span<const std::uint8_t> expected)
{
    std::uint8_t payload[32]{};
    const auto completion = tracker.take(key, payload);
    CHECK(completion.status == rpc_status::ok && completion.state == rpc_state::responded);
    CHECK(completion.remote_status == 123 && completion.size == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        CHECK(payload[i] == (expected[i] ^ 0x5a));
    }
    CHECK(tracker.poll(key).status == rpc_status::unknown_request);
}
} // namespace

int main()
{
    aether_lite_context firmware{};
    aether_lite_registration registrations[1]{};
    std::uint8_t rx[68]{};
    std::uint8_t tx[68]{};
    std::uint8_t scratch[32]{};
    unsigned calls = 0;
    const aether_lite_config config{77,         32, registrations, 1,       rx,
                                    sizeof(rx), tx, sizeof(tx),    scratch, sizeof(scratch)};
    CHECK(aether_lite_init(&firmware, config) == AETHER_LITE_OK);
    CHECK(aether_lite_register(&firmware, 0x104, handle, &calls) == AETHER_LITE_OK);
    std::uint8_t host_tx[68]{};
    std::uint8_t host_rx[68]{};
    stream_rpc_bridge host(77, host_tx, host_rx, 32);
    pending_request entries[2];
    rpc_tracker tracker(host.sender(), entries);
    CHECK(aether_lite_require_negotiation(&firmware) == AETHER_LITE_OK);
    const aether_negotiation_offer offer{1, 1, 32};
    std::uint8_t offer_payload[AETHER_NEGOTIATION_OFFER_SIZE]{};
    CHECK(aether::protocol::encode_offer(offer, offer_payload).status == AETHER_NEGOTIATION_OK);
    const auto negotiation = tracker.submit(AETHER_NEGOTIATION_CONTRACT, offer_payload);
    CHECK(negotiation.status == rpc_status::ok);
    transmit_request(host, firmware);
    CHECK(calls == 0);
    receive_response(host, tracker, firmware);
    std::uint8_t negotiated_payload[12]{};
    const auto negotiation_completion = tracker.take(negotiation.key, negotiated_payload);
    CHECK(negotiation_completion.status == rpc_status::ok &&
          negotiation_completion.state == rpc_state::responded);
    const auto agreement =
        aether::protocol::decode_response(offer, negotiation_completion.remote_status,
                                          {negotiated_payload, negotiation_completion.size});
    CHECK(agreement.status == AETHER_NEGOTIATION_OK && agreement.version == 1 &&
          agreement.max_payload == 32);
    const std::uint8_t first_payload[]{1, 2, 3, 4, 5, 6, 7, 8};
    const auto first = tracker.submit(0x104, first_payload);
    CHECK(first.status == rpc_status::ok);
    const auto blocked_submission = tracker.submit(0x104, {});
    CHECK(blocked_submission.status == rpc_status::transport_rejected);
    CHECK(blocked_submission.transport_status == error::full);
    transmit_request(host, firmware);
    CHECK(calls == 1);
    CHECK(tracker.poll(first.key).status == rpc_status::pending);

    const std::uint8_t second_payload[]{9, 10};
    const auto second = tracker.submit(0x104, second_payload);
    CHECK(second.status == rpc_status::ok);
    const auto waiting = host.tx_view();
    CHECK(!waiting.empty());
    const auto firmware_blocked =
        aether_lite_feed(&firmware, waiting.data(), waiting.size(), waiting.size(), 1);
    CHECK(firmware_blocked.status == AETHER_LITE_BACKPRESSURE && firmware_blocked.consumed == 0);
    CHECK(calls == 1);
    receive_response(host, tracker, firmware);
    check_completion(tracker, first.key, first_payload);
    CHECK(calls == 1 && tracker.poll(second.key).status == rpc_status::pending);
    transmit_request(host, firmware);
    CHECK(calls == 2);
    receive_response(host, tracker, firmware);
    check_completion(tracker, second.key, second_payload);
    CHECK(calls == 2 && host.tx_view().empty());
    CHECK(aether_lite_tx_view(&firmware).size == 0);
    const std::uint8_t notification_payload[]{81, 82};
    CHECK(aether_lite_send_notification(&firmware, 0x105, notification_payload,
                                        sizeof(notification_payload)) == AETHER_LITE_OK);
    const auto notification_bytes = aether_lite_tx_view(&firmware);
    const auto notification =
        decode_wire({notification_bytes.data, notification_bytes.size}, agreement.max_payload);
    CHECK(notification.status == wire_status::ok &&
          notification.metadata.kind == wire_kind::notification);
    CHECK(notification.metadata.generation == 77 && notification.metadata.correlation == 0);
    CHECK(notification.metadata.contract_id == 0x105 && notification.payload.size() == 2 &&
          notification.payload[1] == 82);
    CHECK(aether_lite_unregister(&firmware, 0x104) == AETHER_LITE_BUSY);
    CHECK(aether_lite_tx_consume(&firmware, notification_bytes.size) == AETHER_LITE_OK);
    CHECK(aether_lite_unregister(&firmware, 0x104) == AETHER_LITE_OK);
    const auto removed = tracker.submit(0x104, {});
    CHECK(removed.status == rpc_status::ok);
    transmit_request(host, firmware);
    receive_response(host, tracker, firmware);
    const auto rejected = tracker.take(removed.key, {});
    CHECK(rejected.status == rpc_status::ok &&
          rejected.remote_status == AETHER_LITE_REMOTE_UNKNOWN_CONTRACT);
    CHECK(rejected.size == 0 && calls == 2);
    CHECK(aether_lite_shutdown(&firmware) == AETHER_LITE_OK);
    tracker.shutdown();
    CHECK(tracker.submit(0x104, {}).status == rpc_status::stopped);
    std::puts("bounded C++ RPC tracker / C99 service passed with fragmented input, partial TX and "
              "backpressure");
}

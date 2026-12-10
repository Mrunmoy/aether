// SPDX-License-Identifier: MIT
#include "aether/core/stream_rpc.hpp"
#include "aether/negotiation.h"
#include "check.hpp"
#include "temperature_core.hpp"
#include "temperature_device.h"

#include <algorithm>
#include <cstring>
namespace core = aether::core;
namespace api = aether::generated::temperature;
// This local byte link executes both real protocol stacks, fragmenting traffic.
// A UART/socket driver would consume only bytes actually written and refeed
// unconsumed input. It would own native readiness and session reconnection.
static void exchange(core::stream_rpc_bridge& bridge, core::rpc_tracker& tracker,
                     temperature_device& device)
{
    while (!bridge.tx_view().empty())
    {
        const auto bytes = bridge.tx_view();
        const auto count = std::min<std::size_t>(3, bytes.size());
        const auto fed = aether_lite_feed(&device.runtime, bytes.data(), count, count, 1);
        // A queued response reports backpressure: drain TX before feeding another request.
        REQUIRE(fed.status == AETHER_LITE_OK || fed.status == AETHER_LITE_BACKPRESSURE);
        REQUIRE(fed.consumed == count && fed.rejected == 0);
        if (fed.status == AETHER_LITE_BACKPRESSURE)
            REQUIRE(count == bytes.size());
        REQUIRE(bridge.tx_consume(fed.consumed) == core::error::ok);
    }
    for (;;)
    {
        const auto bytes = aether_lite_tx_view(&device.runtime);
        REQUIRE(bytes.status == AETHER_LITE_OK);
        if (bytes.size == 0)
            break;
        const auto count = std::min<std::size_t>(3, bytes.size);
        const auto fed = bridge.feed(tracker, {bytes.data, count}, count, 1);
        REQUIRE(fed.status == core::stream_rpc_status::ok && fed.consumed == count);
        REQUIRE(aether_lite_tx_consume(&device.runtime, fed.consumed) == AETHER_LITE_OK);
    }
}
int main()
{
    temperature_device device{};
    REQUIRE(temperature_device_init(&device) == AETHER_LITE_OK);
    std::uint8_t tx[core::k_stream_rpc_buffer_size]{}, rx[core::k_stream_rpc_buffer_size]{};
    core::stream_rpc_bridge bridge(77, tx, rx);
    core::pending_request pending[1];
    core::rpc_tracker tracker(bridge.sender(), pending);
    std::uint8_t bytes[64];
    const aether_negotiation_offer offer{1, 1, 48};
    const auto encoded = aether_negotiation_encode_offer(offer, bytes, sizeof(bytes));
    REQUIRE(encoded.status == AETHER_NEGOTIATION_OK);
    const auto request = tracker.submit(AETHER_NEGOTIATION_CONTRACT, {bytes, encoded.size});
    REQUIRE(request.status == core::rpc_status::ok);
    exchange(bridge, tracker, device);
    const auto agreement = tracker.take(request.key, bytes);
    REQUIRE(agreement.status == core::rpc_status::ok &&
            agreement.state == core::rpc_state::responded);
    REQUIRE(
        aether_negotiation_decode_response(offer, agreement.remote_status, bytes, agreement.size)
            .status == AETHER_NEGOTIATION_OK);
    api::client client(tracker);
    api::read_request input{};
    const std::uint8_t name[]{'p', 'r', 'o', 'b', 'e', '-', 0xc2, 0xb5};
    input.requested_name.size = sizeof(name);
    std::copy(std::begin(name), std::end(name), input.requested_name.values.begin());
    const auto submitted = client.submit_read(input, {true, 100});
    REQUIRE(submitted.codec == api::codec_status::ok &&
            submitted.operation.status == core::rpc_status::ok);
    exchange(bridge, tracker, device);
    api::read_response response{};
    const auto completion = client.collect_read(submitted.ticket, response);
    REQUIRE(completion.codec == api::codec_status::ok &&
            completion.operation.status == core::rpc_status::ok);
    REQUIRE(completion.operation.state == core::rpc_state::responded &&
            completion.operation.remote_status == 0);
    REQUIRE(response.celsius == 23.5f && response.sensor_name.size == sizeof(name));
    REQUIRE(std::memcmp(response.sensor_name.values.data(), name, sizeof(name)) == 0);
    REQUIRE(temperature_device_stop(&device) == AETHER_LITE_OK);
    tracker.shutdown();
    REQUIRE(bridge.abort(tracker) == core::stream_rpc_status::ok);
    std::printf("temperature: %.*s = %.1f C (modeled sample, generated C++/C99)\n",
                static_cast<int>(response.sensor_name.size),
                reinterpret_cast<const char*>(response.sensor_name.values.data()),
                static_cast<double>(response.celsius));
}

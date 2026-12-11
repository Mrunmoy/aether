#include "aether/core/stream_rpc.hpp"
#include "cross_service.h"
#include "sensor_core.h"
#include "sensor_core.hpp"
#include "telemetry_core.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>
namespace api = aether::generated::telemetry;
namespace core = aether::core;
void check(bool b, int line)
{
    if (!b)
    {
        std::fprintf(stderr, "cross check %d\n", line);
        std::exit(1);
    }
}
#define CHECK(x) check((x), __LINE__)
void transfer(core::stream_rpc_bridge& bridge, core::rpc_tracker& tracker)
{
    while (!bridge.tx_view().empty())
    {
        auto bytes = bridge.tx_view();
        auto fed = aether_lite_feed(cross_runtime(), bytes.data(), 1, 1, 1);
        CHECK(fed.consumed == 1);
        CHECK(bridge.tx_consume(1) == core::error::ok);
    }
    for (;;)
    {
        auto bytes = aether_lite_tx_view(cross_runtime());
        if (bytes.size == 0)
            break;
        auto fed = bridge.feed(tracker, {bytes.data, 1}, 1, 1);
        CHECK(fed.consumed == 1 && fed.status == core::stream_rpc_status::ok);
        CHECK(aether_lite_tx_consume(cross_runtime(), 1) == AETHER_LITE_OK);
    }
}
int main()
{
    cross_init();
    std::uint8_t tx[84]{}, rx[84]{};
    core::stream_rpc_bridge bridge(77, tx, rx);
    core::pending_request entries[2];
    core::rpc_tracker tracker(bridge.sender(), entries);
    const std::uint8_t offer[12]{1, 1, 0, 0, 48, 0, 0, 0, 0, 0, 0, 0};
    auto negotiation = tracker.submit(0, offer);
    CHECK(negotiation.status == core::rpc_status::ok);
    transfer(bridge, tracker);
    std::uint8_t scratch[64]{};
    CHECK(tracker.take(negotiation.key, scratch).remote_status == 0 && scratch[0] == 1);
    api::client client(tracker);
    api::exchange_request value{};
    value.value.samples.size = 2;
    value.value.samples.values[0] = 0x1234;
    value.value.samples.values[1] = 9;
    auto encoded = api::encode_exchange_request(value, scratch);
    CHECK(encoded.size == 12);
    const std::uint8_t golden[]{3, 0, 7, 0, 0, 0, 2, 0, 0x34, 0x12, 9, 0};
    for (std::size_t i = 0; i < sizeof(golden); ++i)
        CHECK(scratch[i] == golden[i]);
    telemetry_exchange_request c_value{};
    CHECK(telemetry_decode_exchange_request(scratch, encoded.size, &c_value) == TELEMETRY_OK);
    CHECK(c_value.value.samples.values[0] == 0x1234);
    auto submitted = client.submit_exchange(value);
    CHECK(submitted.operation.status == core::rpc_status::ok);
    transfer(bridge, tracker);
    CHECK(cross_calls() == 1);
    api::exchange_response result{};
    auto completion = client.collect_exchange(submitted.ticket, result);
    CHECK(completion.codec == api::codec_status::ok && completion.operation.remote_status == 7);
    CHECK(result.result.samples.size == 2 && result.result.samples.values[0] == 0x1235 &&
          result.result.samples.values[1] == 10);
    // Invalid schema payload reaches generated C dispatcher but never invokes handler.
    scratch[0] = 4;
    auto invalid = tracker.submit(api::k_service_id, {scratch, encoded.size});
    transfer(bridge, tracker);
    auto failed = client.collect_exchange({invalid.key}, result);
    CHECK(failed.codec == api::codec_status::remote_failure);
    CHECK(failed.operation.remote_status == AETHER_LITE_REMOTE_HANDLER_FAILURE &&
          cross_calls() == 1);
    // C99 signed, enum, and fixed-array codecs exchange actual C++ encoded values.
    namespace sensor = aether::generated::sensor;
    sensor::sample sample{0x1234, -2, true};
    CHECK(sensor::encode_sample(sample, scratch).status == sensor::codec_status::ok);
    sensor_sample c_sample{};
    CHECK(sensor_decode_sample(scratch, 7, &c_sample) == SENSOR_OK && c_sample.delta == -2);
    std::size_t size = 99;
    CHECK(sensor_encode_sample(&c_sample, scratch, sizeof(scratch), &size) == SENSOR_OK &&
          size == 7);
    sensor::sample copy{};
    CHECK(sensor::decode_sample({scratch, size}, copy) == sensor::codec_status::ok &&
          copy.delta == -2);
    scratch[6] = 2;
    CHECK(sensor_decode_sample(scratch, 7, &c_sample) == SENSOR_VALUE && c_sample.valid == 1);
    c_sample.valid = 2;
    scratch[0] = 99;
    CHECK(sensor_encode_sample(&c_sample, scratch, sizeof(scratch), &size) == SENSOR_VALUE &&
          scratch[0] == 99);
    sensor::integer_set limits{};
    limits.a = std::numeric_limits<std::int8_t>::min();
    limits.b = std::numeric_limits<std::int16_t>::min();
    limits.c = std::numeric_limits<std::int32_t>::min();
    limits.d = std::numeric_limits<std::int64_t>::min();
    limits.h = std::numeric_limits<std::uint64_t>::max();
    auto numeric = sensor::encode_integer_set(limits, scratch);
    sensor_integer_set c_limits{};
    CHECK(numeric.status == sensor::codec_status::ok);
    CHECK(sensor_decode_integer_set(scratch, numeric.size, &c_limits) == SENSOR_OK);
    CHECK(c_limits.a == limits.a && c_limits.b == limits.b && c_limits.c == limits.c &&
          c_limits.d == limits.d && c_limits.h == limits.h);
    CHECK(sensor_encode_integer_set(&c_limits, scratch, sizeof(scratch), &size) == SENSOR_OK);
    sensor::integer_set limits_copy{};
    CHECK(sensor::decode_integer_set({scratch, size}, limits_copy) == sensor::codec_status::ok &&
          limits_copy.d == limits.d);
    sensor::palette colors{{sensor::mode::off, sensor::mode::on}};
    CHECK(sensor::encode_palette(colors, scratch).status == sensor::codec_status::ok);
    sensor_palette c_colors{};
    CHECK(sensor_decode_palette(scratch, 8, &c_colors) == SENSOR_OK && c_colors.states[1] == 2);
    scratch[0] = 3;
    CHECK(sensor_decode_palette(scratch, 8, &c_colors) == SENSOR_VALUE && c_colors.states[0] == 0);
    std::uint8_t bounded[]{3, 0, 7, 0, 0, 0, 4, 0};
    CHECK(telemetry_decode_exchange_request(bounded, sizeof(bounded), &c_value) == TELEMETRY_VALUE);
    CHECK(c_value.value.samples.size == 2);
    std::puts("generated C++/C99 service interoperability passed");
}

// SPDX-License-Identifier: MIT
#include "sensor_core.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
namespace api = aether::generated::sensor;
namespace core = aether::core;

void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Generated core binding check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

void codec_vectors()
{
    api::sample value{0x1234, -2, true};
    std::array<std::uint8_t, 7> bytes{};
    const std::uint8_t expected[7]{0x34, 0x12, 0xfe, 0xff, 0xff, 0xff, 1};
    const auto encoded = api::encode_sample(value, bytes);
    CHECK(encoded.status == api::codec_status::ok && encoded.size == 7);
    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        CHECK(bytes[i] == expected[i]);
    }
    api::sample decoded{99, 88, false};
    CHECK(api::decode_sample(bytes, decoded) == api::codec_status::ok);
    CHECK(decoded.value == 0x1234 && decoded.delta == -2 && decoded.valid);
    decoded = {99, 88, false};
    bytes[6] = 2;
    CHECK(api::decode_sample(bytes, decoded) == api::codec_status::invalid_value);
    CHECK(decoded.value == 99 && decoded.delta == 88 && !decoded.valid);
    CHECK(api::decode_sample(std::span(bytes).first(6), decoded) == api::codec_status::malformed);
    CHECK(decoded.value == 99);
    std::array<std::uint8_t, 8> extra{};
    CHECK(api::decode_sample(extra, decoded) == api::codec_status::malformed);
    std::uint8_t small[1]{0x5a};
    CHECK(api::encode_sample(value, small).status == api::codec_status::insufficient_capacity);
    CHECK(small[0] == 0x5a);

    api::mode mode = api::mode::on;
    std::uint8_t enum_bytes[4]{3, 0, 0, 0};
    CHECK(api::decode_mode(enum_bytes, mode) == api::codec_status::invalid_value);
    CHECK(mode == api::mode::on);
    CHECK(api::encode_mode(static_cast<api::mode>(3), enum_bytes).status ==
          api::codec_status::invalid_value);
    CHECK(enum_bytes[0] == 3);
    CHECK(api::encode_mode(api::mode::enabled, enum_bytes).status == api::codec_status::ok);
    CHECK(enum_bytes[0] == 2 && enum_bytes[1] == 0);

    api::exchange_request request{};
    request.samples[0] = value;
    request.samples[1] = {0x5678, 3, false};
    std::array<std::uint8_t, api::k_exchange_request_encoded_size> request_bytes{};
    CHECK(api::encode_exchange_request(request, request_bytes).status == api::codec_status::ok);
    const std::uint8_t request_vector[20]{3,    0,    7, 0,    0,    0, 0x34, 0x12, 0xfe, 0xff,
                                          0xff, 0xff, 1, 0x78, 0x56, 3, 0,    0,    0,    0};
    for (std::size_t i = 0; i < request_bytes.size(); ++i)
    {
        CHECK(request_bytes[i] == request_vector[i]);
    }
    api::exchange_request other{};
    other.samples[0].value = 77;
    request_bytes[0] = 4;
    CHECK(api::decode_exchange_request(request_bytes, other) ==
          api::codec_status::version_mismatch);
    CHECK(other.samples[0].value == 77);
    request_bytes[0] = 3;
    request_bytes[2] = 8;
    CHECK(api::decode_exchange_request(request_bytes, other) == api::codec_status::method_mismatch);

    api::outer nested{};
    nested.groups[1].items[0] = value;
    std::array<std::uint8_t, api::k_outer_encoded_size> nested_bytes{};
    CHECK(api::encode_outer(nested, nested_bytes).status == api::codec_status::ok);
    api::outer nested_copy{};
    CHECK(api::decode_outer(nested_bytes, nested_copy) == api::codec_status::ok);
    CHECK(nested_copy.groups[1].items[0].delta == -2 && nested_copy.groups[1].items[0].valid);
    api::palette palette{{api::mode::off, api::mode::on}};
    std::array<std::uint8_t, api::k_palette_encoded_size> palette_bytes{};
    CHECK(api::encode_palette(palette, palette_bytes).status == api::codec_status::ok);
    api::palette palette_copy{};
    CHECK(api::decode_palette(palette_bytes, palette_copy) == api::codec_status::ok);
    CHECK(palette_copy.states[1] == api::mode::on);

    api::integer_set numbers{std::numeric_limits<std::int8_t>::min(),
                             std::numeric_limits<std::int16_t>::min(),
                             std::numeric_limits<std::int32_t>::min(),
                             std::numeric_limits<std::int64_t>::min(),
                             std::numeric_limits<std::uint8_t>::max(),
                             std::numeric_limits<std::uint16_t>::max(),
                             std::numeric_limits<std::uint32_t>::max(),
                             std::numeric_limits<std::uint64_t>::max(),
                             true};
    std::array<std::uint8_t, api::k_integer_set_encoded_size> integer_bytes{};
    CHECK(api::encode_integer_set(numbers, integer_bytes).status == api::codec_status::ok);
    api::integer_set integer_copy{};
    CHECK(api::decode_integer_set(integer_bytes, integer_copy) == api::codec_status::ok);
    CHECK(integer_copy.a == numbers.a && integer_copy.b == numbers.b &&
          integer_copy.c == numbers.c);
    CHECK(integer_copy.d == numbers.d && integer_copy.e == numbers.e &&
          integer_copy.f == numbers.f);
    CHECK(integer_copy.g == numbers.g && integer_copy.h == numbers.h && integer_copy.flag);
}

void typed_async_exchange()
{
    core::message_slot request_slots[4];
    core::message_slot response_slots[1];
    core::channel requests(request_slots);
    core::channel responses(response_slots);
    core::pending_request entries[4];
    core::rpc_tracker tracker(core::as_sender(requests), entries);
    api::client client(tracker);
    api::exchange_request first_input{};
    first_input.samples[0] = {10, -2, true};
    api::exchange_request second_input{};
    second_input.samples[0] = {20, 3, true};
    const auto first = client.submit_exchange(first_input);
    const auto second = client.submit_exchange(second_input);
    CHECK(first.codec == api::codec_status::ok && first.operation.status == core::rpc_status::ok);
    CHECK(second.codec == api::codec_status::ok && second.operation.status == core::rpc_status::ok);
    CHECK(first.ticket.key.id != second.ticket.key.id);
    std::uint8_t frame[64];
    api::exchange_request decoded[2];
    api::exchange_ticket tickets[2];
    api::exchange_response prepared[2];
    std::size_t handler_runs = 0;
    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto received = requests.receive(1, frame);
        CHECK(received.status == core::error::ok);
        const auto info = api::server::inspect(received.contract_id, {frame, received.size});
        CHECK(info.status == api::codec_status::ok && info.method_id == 7);
        CHECK(api::server::decode_exchange(received.contract_id, {frame, received.size}, decoded[i],
                                           tickets[i]) == api::codec_status::ok);
        // Application handler executes once; prepared output survives send rejection.
        ++handler_runs;
        prepared[i] = {decoded[i].samples[0], api::mode::on};
        prepared[i].result.value = static_cast<std::uint16_t>(prepared[i].result.value + 1);
    }
    CHECK(api::server::respond_exchange(core::as_sender(responses), 1, tickets[1], -1, prepared[1])
              .codec == api::codec_status::invalid_value);
    auto sent =
        api::server::respond_exchange(core::as_sender(responses), 1, tickets[1], 7, prepared[1]);
    CHECK(sent.codec == api::codec_status::ok && sent.transport == core::error::ok);
    sent = api::server::respond_exchange(core::as_sender(responses), 1, tickets[0], 0, prepared[0]);
    CHECK(sent.codec == api::codec_status::ok && sent.transport == core::error::full);
    api::exchange_response first_output{};
    first_output.result.value = 77;
    CHECK(client.collect_exchange(first.ticket, first_output).operation.status ==
          core::rpc_status::pending);
    CHECK(first_output.result.value == 77);
    const auto second_frame = responses.receive(1, frame);
    CHECK(second_frame.status == core::error::ok);
    CHECK(client.accept_response(99, {frame, second_frame.size}) ==
          core::rpc_status::contract_mismatch);
    CHECK(client.accept_response(api::k_service_id, {frame, second_frame.size}) ==
          core::rpc_status::ok);
    api::exchange_response second_output{};
    const auto collected_second = client.collect_exchange(second.ticket, second_output);
    CHECK(collected_second.codec == api::codec_status::ok);
    CHECK(collected_second.operation.status == core::rpc_status::ok);
    CHECK(std::bit_cast<std::int32_t>(collected_second.operation.remote_status) == 7);
    CHECK(second_output.result.value == 21 && second_output.state == api::mode::on);
    sent = api::server::respond_exchange(core::as_sender(responses), 1, tickets[0], 0, prepared[0]);
    CHECK(sent.transport == core::error::ok && handler_runs == 2);
    const auto first_frame = responses.receive(1, frame);
    CHECK(first_frame.status == core::error::ok);
    CHECK(client.accept_response(api::k_service_id, {frame, first_frame.size}) ==
          core::rpc_status::ok);
    CHECK(client.collect_exchange(first.ticket, first_output).codec == api::codec_status::ok);
    CHECK(first_output.result.value == 11);

    const auto timeout = client.submit_ping({}, {true, 10});
    const auto cancelled = client.submit_ping({});
    CHECK(timeout.operation.status == core::rpc_status::ok &&
          cancelled.operation.status == core::rpc_status::ok);
    CHECK(tracker.expire(10) == core::rpc_status::ok);
    CHECK(tracker.cancel(cancelled.ticket.key) == core::rpc_status::ok);
    api::ping_response ping{123};
    CHECK(client.collect_ping(timeout.ticket, ping).operation.state == core::rpc_state::timed_out);
    CHECK(client.collect_ping(cancelled.ticket, ping).operation.state ==
          core::rpc_state::cancelled);
    CHECK(ping.count == 123);
    // Cancellation is local; both requests remain messages requiring application disposal.
    CHECK(requests.receive(1, frame).status == core::error::ok);
    CHECK(requests.receive(1, frame).status == core::error::ok);

    const auto malformed = client.submit_ping({});
    CHECK(malformed.operation.status == core::rpc_status::ok);
    const auto ping_frame = requests.receive(1, frame);
    CHECK(ping_frame.status == core::error::ok);
    api::ping_ticket ping_ticket{};
    api::ping_request ping_request{};
    CHECK(api::server::decode_ping(api::k_service_id, {frame, ping_frame.size}, ping_request,
                                   ping_ticket) == api::codec_status::ok);
    const auto before = ping_ticket.key.id;
    frame[18] = 99;
    CHECK(api::server::inspect(api::k_service_id, {frame, ping_frame.size}).status ==
          api::codec_status::unknown_method);
    CHECK(api::server::decode_ping(api::k_service_id, {frame, ping_frame.size}, ping_request,
                                   ping_ticket) == api::codec_status::method_mismatch);
    CHECK(ping_ticket.key.id == before);
    sent = api::server::respond_ping(core::as_sender(responses), 1, ping_ticket, 0, {456});
    CHECK(sent.transport == core::error::ok);
    const auto malformed_frame = responses.receive(1, frame);
    CHECK(malformed_frame.status == core::error::ok);
    frame[20] = 99;
    CHECK(client.accept_response(api::k_service_id, {frame, malformed_frame.size}) ==
          core::rpc_status::ok);
    const auto malformed_result = client.collect_ping(malformed.ticket, ping);
    CHECK(malformed_result.codec == api::codec_status::version_mismatch && ping.count == 123);
    CHECK(tracker.poll(malformed.ticket.key).status == core::rpc_status::unknown_request);
    tracker.shutdown();
}
} // namespace

int main()
{
    codec_vectors();
    typed_async_exchange();
    std::puts("generated core_cpp codecs and async bindings passed");
}

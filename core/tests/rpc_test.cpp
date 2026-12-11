// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
using namespace aether::core;

void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "RPC check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

struct response_frame
{
    std::uint8_t bytes[k_inline_capacity]{};
    std::size_t size{};
};

response_frame response(request_key key, std::uint32_t remote_status,
                        std::span<const std::uint8_t> payload = {})
{
    message_slot slots[1];
    channel output(slots);
    CHECK(send_response(output, 1, 7, key, remote_status, payload) == error::ok);
    response_frame frame;
    const auto received = output.receive(1, frame.bytes);
    CHECK(received.status == error::ok && received.contract_id == 7);
    frame.size = received.size;
    return frame;
}

void consume_request(channel& output, request_key expected)
{
    std::uint8_t bytes[k_inline_capacity];
    const auto received = output.receive(output.generation(), bytes);
    CHECK(received.status == error::ok);
    const auto decoded = decode_request({bytes, received.size});
    CHECK(decoded.status == rpc_status::ok);
    CHECK(decoded.key.id == expected.id && decoded.key.generation == expected.generation);
}

void capacity_and_completion()
{
    message_slot slots[1];
    channel output(slots);
    pending_request entries[1];
    rpc_tracker tracker(output, entries);
    std::uint8_t oversized[k_rpc_request_capacity + 1]{};
    CHECK(tracker.submit(7, oversized).status == rpc_status::invalid_argument);
    CHECK(output.pending() == 0);
    std::uint8_t payload[k_rpc_request_capacity];
    for (std::size_t i = 0; i < sizeof(payload); ++i)
    {
        payload[i] = static_cast<std::uint8_t>(i);
    }
    const auto first = tracker.submit(7, payload);
    CHECK(first.status == rpc_status::ok && first.key.id == 1 && first.key.generation == 1);
    CHECK(tracker.submit(7, {}).status == rpc_status::full);
    CHECK(tracker.poll(first.key).status == rpc_status::pending);
    CHECK(tracker.take(first.key, {}).status == rpc_status::pending);
    std::uint8_t request[k_inline_capacity];
    const auto received = output.receive(1, request);
    CHECK(received.status == error::ok && received.size == k_inline_capacity);
    // Independent prefix vector: generation=1, id=1, little-endian uint64 fields.
    const std::uint8_t prefix[16]{1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    for (std::size_t i = 0; i < sizeof(prefix); ++i)
    {
        CHECK(request[i] == prefix[i]);
    }
    const auto decoded = decode_request({request, received.size});
    CHECK(decoded.status == rpc_status::ok && decoded.payload.size() == sizeof(payload));
    for (std::size_t i = 0; i < sizeof(payload); ++i)
    {
        CHECK(decoded.payload[i] == payload[i]);
    }
    std::uint8_t answer[k_rpc_response_capacity];
    for (std::size_t i = 0; i < sizeof(answer); ++i)
    {
        answer[i] = static_cast<std::uint8_t>(255 - i);
    }
    const auto frame = response(first.key, 0x12345678, answer);
    CHECK(frame.bytes[16] == 0x78 && frame.bytes[17] == 0x56 && frame.bytes[18] == 0x34 &&
          frame.bytes[19] == 0x12);
    CHECK(tracker.accept_response(8, {frame.bytes, frame.size}) == rpc_status::contract_mismatch);
    CHECK(tracker.poll(first.key).status == rpc_status::pending);
    CHECK(tracker.accept_response(7, {frame.bytes, frame.size}) == rpc_status::ok);
    CHECK(tracker.accept_response(7, {frame.bytes, frame.size}) == rpc_status::duplicate_response);
    CHECK(tracker.poll(first.key).state == rpc_state::responded);
    CHECK(tracker.submit(7, {}).status == rpc_status::full);
    std::uint8_t small[1]{19};
    CHECK(tracker.take(first.key, small).status == rpc_status::insufficient_capacity);
    CHECK(small[0] == 19);
    CHECK(tracker.poll(first.key).state == rpc_state::responded);
    std::uint8_t copied[k_rpc_response_capacity];
    const auto completion = tracker.take(first.key, copied);
    CHECK(completion.status == rpc_status::ok && completion.state == rpc_state::responded);
    CHECK(completion.remote_status == 0x12345678 && completion.size == sizeof(answer));
    for (std::size_t i = 0; i < sizeof(answer); ++i)
    {
        CHECK(copied[i] == answer[i]);
    }
    CHECK(tracker.take(first.key, copied).status == rpc_status::unknown_request);
    CHECK(tracker.accept_response(7, {frame.bytes, frame.size}) == rpc_status::unknown_request);
    const auto second = tracker.submit(7, {});
    CHECK(second.status == rpc_status::ok && second.key.id == 2);
    CHECK(tracker.cancel(second.key) == rpc_status::ok);
    CHECK(tracker.take(second.key, {}).state == rpc_state::cancelled);
    const auto rejected = tracker.submit(7, {});
    CHECK(rejected.status == rpc_status::transport_rejected &&
          rejected.transport_status == error::full);
    consume_request(output, second.key);
    const auto third = tracker.submit(7, {});
    CHECK(third.status == rpc_status::ok && third.key.id == 3);
    tracker.shutdown();
    CHECK(tracker.take(third.key, {}).state == rpc_state::shutdown);
    CHECK(tracker.submit(7, {}).status == rpc_status::stopped);
}

void order_deadlines_and_failure()
{
    message_slot slots[4];
    channel output(slots);
    pending_request entries[4];
    rpc_tracker tracker(output, entries);
    const auto first = tracker.submit(7, {}, {true, 100});
    const auto second = tracker.submit(7, {}, {true, 101});
    const auto third = tracker.submit(7, {});
    CHECK(first.status == rpc_status::ok && second.status == rpc_status::ok &&
          third.status == rpc_status::ok);
    consume_request(output, first.key);
    consume_request(output, second.key);
    consume_request(output, third.key);
    const auto third_frame = response(third.key, 3);
    CHECK(tracker.accept_response(7, {third_frame.bytes, third_frame.size}) == rpc_status::ok);
    CHECK(tracker.expire(99) == rpc_status::ok);
    CHECK(tracker.poll(first.key).status == rpc_status::pending);
    CHECK(tracker.expire(100) == rpc_status::ok);
    CHECK(tracker.poll(first.key).state == rpc_state::timed_out);
    CHECK(tracker.expire(99) == rpc_status::clock_regressed);
    CHECK(tracker.poll(second.key).status == rpc_status::pending);
    const auto first_frame = response(first.key, 1);
    CHECK(tracker.accept_response(7, {first_frame.bytes, first_frame.size}) ==
          rpc_status::late_response);
    CHECK(tracker.cancel(first.key) == rpc_status::ok);
    CHECK(tracker.poll(first.key).state == rpc_state::timed_out);
    CHECK(tracker.cancel(second.key) == rpc_status::ok);
    const auto second_frame = response(second.key, 2);
    CHECK(tracker.accept_response(7, {second_frame.bytes, second_frame.size}) ==
          rpc_status::late_response);
    const auto fourth = tracker.submit(7, {});
    CHECK(fourth.status == rpc_status::ok);
    tracker.transport_failed();
    tracker.shutdown();
    CHECK(tracker.take(first.key, {}).state == rpc_state::timed_out);
    CHECK(tracker.take(second.key, {}).state == rpc_state::cancelled);
    CHECK(tracker.take(third.key, {}).remote_status == 3);
    CHECK(tracker.take(fourth.key, {}).state == rpc_state::transport_failure);
    CHECK(tracker.submit(7, {}).status == rpc_status::stopped);
}

void all_out_of_order()
{
    message_slot slots[3];
    channel output(slots);
    pending_request entries[3];
    rpc_tracker tracker(output, entries);
    request_key keys[3];
    for (std::uint32_t i = 0; i < 3; ++i)
    {
        const auto submitted = tracker.submit(7, {});
        CHECK(submitted.status == rpc_status::ok);
        keys[i] = submitted.key;
    }
    const std::uint32_t order[3]{2, 0, 1};
    for (const std::uint32_t i : order)
    {
        const auto frame = response(keys[i], i + 10);
        CHECK(tracker.accept_response(7, {frame.bytes, frame.size}) == rpc_status::ok);
    }
    for (std::uint32_t i = 0; i < 3; ++i)
    {
        CHECK(tracker.take(keys[i], {}).remote_status == i + 10);
    }
}

void malformed_generation_and_exhaustion()
{
    message_slot slots[1];
    channel output(slots);
    pending_request entries[1];
    rpc_tracker tracker(output, entries, std::numeric_limits<std::uint64_t>::max());
    CHECK(decode_request({}).status == rpc_status::invalid_argument);
    std::uint8_t zeroes[k_inline_capacity + 1]{};
    CHECK(decode_request({zeroes, 16}).status == rpc_status::invalid_argument);
    CHECK(decode_request(zeroes).status == rpc_status::invalid_argument);
    CHECK(tracker.accept_response(7, {}) == rpc_status::invalid_argument);
    CHECK(tracker.accept_response(7, zeroes) == rpc_status::invalid_argument);
    CHECK(tracker.accept_response(7, {zeroes, 20}) == rpc_status::invalid_argument);
    const auto last = tracker.submit(7, {});
    CHECK(last.status == rpc_status::ok &&
          last.key.id == std::numeric_limits<std::uint64_t>::max());
    consume_request(output, last.key);
    CHECK(tracker.submit(7, {}).status == rpc_status::identity_exhausted);
    CHECK(tracker.poll({2, last.key.id}).status == rpc_status::stale_generation);
    const auto stale = response({2, last.key.id}, 0);
    CHECK(tracker.accept_response(7, {stale.bytes, stale.size}) == rpc_status::stale_generation);
    const auto unknown = response({1, 123}, 0);
    CHECK(tracker.accept_response(7, {unknown.bytes, unknown.size}) == rpc_status::unknown_request);
    CHECK(tracker.cancel({1, 123}) == rpc_status::unknown_request);
    std::uint8_t oversized[k_rpc_response_capacity + 1]{};
    CHECK(send_response(output, 1, 7, last.key, 0, oversized) == error::invalid_argument);
    CHECK(send_response(output, 1, 7, {}, 0, {}) == error::invalid_argument);
    CHECK(output.pending() == 0);
    CHECK(tracker.expire(std::numeric_limits<std::uint64_t>::max()) == rpc_status::ok);
    CHECK(tracker.poll(last.key).status == rpc_status::pending);
    CHECK(tracker.cancel(last.key) == rpc_status::ok);
    CHECK(tracker.take(last.key, {}).state == rpc_state::cancelled);
    CHECK(tracker.submit(7, {}).status == rpc_status::identity_exhausted);
    CHECK(output.close(1) == error::ok);
    CHECK(output.reopen() == error::ok);
    CHECK(tracker.submit(7, {}).status == rpc_status::stale_generation);

    pending_request invalid_entries[1];
    rpc_tracker invalid_id(output, invalid_entries, 0);
    CHECK(invalid_id.submit(7, {}).status == rpc_status::invalid_argument);
    rpc_tracker empty(output, {});
    CHECK(empty.submit(7, {}).status == rpc_status::invalid_argument);
    CHECK(empty.expire(0) == rpc_status::invalid_argument);
}

struct recording_sender
{
    std::uint64_t generation{17};
    std::size_t generation_calls{};
    std::size_t send_calls{};
    std::size_t accepted{};
    bool reject{};
    std::uint32_t contract_id{};
    std::size_t size{};
    std::uint8_t bytes[k_inline_capacity]{};
};

std::uint64_t recorded_generation(void* context) noexcept
{
    auto& recorder = *static_cast<recording_sender*>(context);
    ++recorder.generation_calls;
    return recorder.generation;
}

error record_message(void* context, std::uint64_t generation, std::uint32_t contract_id,
                     std::span<const std::uint8_t> payload) noexcept
{
    auto& recorder = *static_cast<recording_sender*>(context);
    ++recorder.send_calls;
    if (generation != recorder.generation)
    {
        return error::stale_generation;
    }
    if (recorder.reject)
    {
        return error::full;
    }
    if (payload.size() > sizeof(recorder.bytes))
    {
        return error::invalid_argument;
    }
    recorder.contract_id = contract_id;
    recorder.size = payload.size();
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        recorder.bytes[i] = payload[i];
    }
    ++recorder.accepted;
    return error::ok;
}

void injected_sender_without_channel()
{
    // No channel or channel slots participate in this path. The injected
    // publication boundary records a complete frame directly.
    recording_sender recorder;
    const message_sender sender{&recorder, recorded_generation, record_message};
    CHECK(sender.valid() && sender.generation() == 17);
    pending_request entries[2];
    rpc_tracker tracker(sender, entries);
    const std::uint8_t payload[2]{21, 34};
    recorder.reject = true;
    const auto rejected = tracker.submit(8, payload, {true, 50});
    CHECK(rejected.status == rpc_status::transport_rejected &&
          rejected.transport_status == error::full);
    CHECK(recorder.accepted == 0 && recorder.send_calls == 1);
    recorder.reject = false;
    const auto first = tracker.submit(8, payload, {true, 50});
    CHECK(first.status == rpc_status::ok && first.key.id == 1 && first.key.generation == 17);
    CHECK(recorder.accepted == 1 && recorder.send_calls == 2 && recorder.contract_id == 8);
    const auto decoded = decode_request({recorder.bytes, recorder.size});
    CHECK(decoded.status == rpc_status::ok && decoded.key.id == first.key.id);
    CHECK(decoded.payload.size() == sizeof(payload) && decoded.payload[0] == 21 &&
          decoded.payload[1] == 34);
    CHECK(tracker.expire(49) == rpc_status::ok);
    CHECK(tracker.poll(first.key).status == rpc_status::pending);
    CHECK(tracker.expire(50) == rpc_status::ok);
    CHECK(tracker.take(first.key, {}).state == rpc_state::timed_out);
    const auto second = tracker.submit(8, {});
    CHECK(second.status == rpc_status::ok && second.key.id == 2);
    tracker.shutdown();
    CHECK(tracker.take(second.key, {}).state == rpc_state::shutdown);
    const auto before_stopped = recorder.send_calls;
    CHECK(tracker.submit(8, {}).status == rpc_status::stopped);
    CHECK(recorder.send_calls == before_stopped);

    // Response publication uses the same injected boundary, with no queue adapter.
    CHECK(send_response(sender, 17, 8, second.key, 0x12345678, payload) == error::ok);
    CHECK(recorder.size == k_rpc_response_prefix + sizeof(payload));
    CHECK(recorder.bytes[16] == 0x78 && recorder.bytes[19] == 0x12);
    CHECK(recorder.bytes[20] == 21 && recorder.bytes[21] == 34);
    CHECK(sender.send(16, 8, {}) == error::stale_generation);
    const auto before_invalid = recorder.send_calls;
    CHECK(sender.send(0, 8, {}) == error::invalid_argument);
    CHECK(recorder.send_calls == before_invalid);

    pending_request changed_entries[1];
    rpc_tracker changed(sender, changed_entries);
    recorder.generation = 18;
    CHECK(changed.submit(8, {}).status == rpc_status::stale_generation);
    CHECK(recorder.send_calls == before_invalid);
}

void missing_sender_callbacks()
{
    recording_sender recorder;
    const message_sender missing_generation{&recorder, nullptr, record_message};
    const message_sender missing_send{&recorder, recorded_generation, nullptr};
    pending_request first_entries[1];
    pending_request second_entries[1];
    rpc_tracker first(missing_generation, first_entries);
    rpc_tracker second(missing_send, second_entries);
    CHECK(!missing_generation.valid() && !missing_send.valid());
    CHECK(missing_generation.generation() == 0 && missing_send.generation() == 0);
    CHECK(first.submit(7, {}).status == rpc_status::invalid_argument);
    CHECK(second.submit(7, {}).status == rpc_status::invalid_argument);
    CHECK(missing_generation.send(1, 7, {}) == error::invalid_argument);
    CHECK(send_response(missing_send, 1, 7, {1, 1}, 0, {}) == error::invalid_argument);
    CHECK(recorder.generation_calls == 0 && recorder.send_calls == 0);
    pending_request unavailable_entries[1];
    recorder.generation = 0;
    rpc_tracker unavailable(message_sender{&recorder, recorded_generation, record_message},
                            unavailable_entries);
    CHECK(unavailable.submit(7, {}).status == rpc_status::invalid_argument);
    CHECK(recorder.send_calls == 0);
}
} // namespace

int main()
{
    capacity_and_completion();
    order_deadlines_and_failure();
    all_out_of_order();
    malformed_generation_and_exhaustion();
    injected_sender_without_channel();
    missing_sender_callbacks();
    std::printf("RPC tests passed; pending entry=%zu bytes, tracker=%zu bytes\n",
                sizeof(pending_request), sizeof(rpc_tracker));
}

// SPDX-License-Identifier: MIT
#include "aether/core/stream_rpc.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace aether::core;

void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Stream RPC check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

struct encoded_frame
{
    std::array<std::uint8_t, k_stream_rpc_buffer_size> bytes{};
    std::size_t size{};
    std::span<const std::uint8_t> view() const noexcept
    {
        return {bytes.data(), size};
    }
};

encoded_frame frame(wire_kind kind, request_key key, std::uint32_t contract,
                    std::span<const std::uint8_t> payload)
{
    encoded_frame result;
    const auto encoded = encode_wire({kind, key.generation, key.id, contract}, payload,
                                     result.bytes, k_stream_rpc_max_payload);
    CHECK(encoded.status == wire_status::ok);
    result.size = encoded.size;
    return result;
}

encoded_frame response(request_key key, std::uint32_t status,
                       std::span<const std::uint8_t> payload = {}, std::uint32_t contract = 42)
{
    std::uint8_t bytes[k_stream_rpc_max_payload];
    CHECK(payload.size() <= k_rpc_response_capacity);
    for (std::size_t i = 0; i < 4; ++i)
    {
        bytes[i] = static_cast<std::uint8_t>((status >> (i * 8U)) & 0xffU);
    }
    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        bytes[4 + i] = payload[i];
    }
    return frame(wire_kind::response, key, contract, {bytes, 4 + payload.size()});
}

void bounds_and_tx()
{
    std::uint8_t tx[k_stream_rpc_buffer_size];
    std::uint8_t rx[k_stream_rpc_buffer_size];
    stream_rpc_bridge invalid_generation(0, tx, rx);
    stream_rpc_bridge invalid_limit(1, tx, rx, 65);
    stream_rpc_bridge invalid_minimum(1, tx, rx, 3);
    stream_rpc_bridge overlapping(1, tx, tx);
    stream_rpc_bridge too_small(1, std::span(tx).first(83), rx);
    CHECK(invalid_generation.generation() == 0 && invalid_limit.generation() == 0);
    CHECK(invalid_minimum.generation() == 0 && overlapping.generation() == 0);
    CHECK(too_small.tx_consume(0) == error::invalid_argument);
    stream_rpc_bridge bridge(77, tx, rx);
    pending_request entries[2];
    rpc_tracker tracker(bridge.sender(), entries);
    CHECK(bridge.tx_view().empty());
    CHECK(bridge.tx_consume(1) == error::invalid_argument);
    std::uint8_t payload[k_rpc_request_capacity];
    for (std::size_t i = 0; i < sizeof(payload); ++i)
    {
        payload[i] = static_cast<std::uint8_t>(i);
    }
    const auto first = tracker.submit(42, payload);
    CHECK(first.status == rpc_status::ok && bridge.tx_view().size() == k_stream_rpc_buffer_size);
    const auto request = decode_wire(bridge.tx_view(), k_stream_rpc_max_payload);
    CHECK(request.status == wire_status::ok && request.metadata.kind == wire_kind::request);
    CHECK(request.metadata.generation == 77 && request.metadata.correlation == first.key.id);
    CHECK(request.metadata.contract_id == 42 && request.payload.size() == sizeof(payload));
    for (std::size_t i = 0; i < sizeof(payload); ++i)
    {
        CHECK(request.payload[i] == payload[i]);
    }
    CHECK(bridge.tx_consume(7) == error::ok);
    const auto remaining = bridge.tx_view().size();
    CHECK(remaining == k_stream_rpc_buffer_size - 7);
    const auto rejected = tracker.submit(42, {});
    CHECK(rejected.status == rpc_status::transport_rejected &&
          rejected.transport_status == error::full);
    CHECK(bridge.tx_consume(remaining + 1) == error::invalid_argument);
    CHECK(bridge.tx_view().size() == remaining);
    CHECK(bridge.tx_consume(remaining) == error::ok && bridge.tx_view().empty());
    const auto second = tracker.submit(42, {});
    CHECK(second.status == rpc_status::ok && second.key.id == first.key.id + 1);
    CHECK(bridge.tx_consume(bridge.tx_view().size()) == error::ok);

    std::uint8_t answer[k_rpc_response_capacity];
    for (std::size_t i = 0; i < sizeof(answer); ++i)
    {
        answer[i] = static_cast<std::uint8_t>(255 - i);
    }
    const auto reply = response(first.key, 0xdeadbeef, answer);
    const auto budget_zero = bridge.feed(tracker, reply.view(), reply.size, 0);
    CHECK(budget_zero.status == stream_rpc_status::ok && budget_zero.consumed == 0 &&
          budget_zero.frames == 0);
    auto fed = bridge.feed(tracker, reply.view(), 5, 1);
    CHECK(fed.status == stream_rpc_status::ok && fed.consumed == 5 && fed.frames == 0);
    fed = bridge.feed(tracker, reply.view().subspan(5), reply.size, 1);
    CHECK(fed.status == stream_rpc_status::ok && fed.consumed == reply.size - 5);
    CHECK(fed.frames == 1 && fed.counts.completed == 1);
    // A subsequent RX frame overwrites decoder storage but not retained completion.
    const auto other = response(second.key, 2);
    CHECK(bridge.feed(tracker, other.view(), other.size, 1).counts.completed == 1);
    std::uint8_t output[k_rpc_response_capacity];
    const auto completion = tracker.take(first.key, output);
    CHECK(completion.status == rpc_status::ok && completion.remote_status == 0xdeadbeef);
    CHECK(completion.size == sizeof(answer));
    for (std::size_t i = 0; i < sizeof(answer); ++i)
    {
        CHECK(output[i] == answer[i]);
    }
    CHECK(tracker.take(second.key, {}).remote_status == 2);

    std::uint8_t small_tx[40];
    std::uint8_t small_rx[40];
    stream_rpc_bridge limited(8, small_tx, small_rx, 4);
    pending_request limited_entries[1];
    rpc_tracker limited_tracker(limited.sender(), limited_entries);
    std::uint8_t oversized[5]{};
    const auto oversized_result = limited_tracker.submit(1, oversized);
    CHECK(oversized_result.status == rpc_status::transport_rejected);
    CHECK(oversized_result.transport_status == error::invalid_argument &&
          limited.tx_view().empty());
    const auto fitting = limited_tracker.submit(1, std::span(oversized).first(4));
    CHECK(fitting.status == rpc_status::ok && fitting.key.id == 1);
    CHECK(limited.abort(limited_tracker) == stream_rpc_status::ok);
    CHECK(limited_tracker.take(fitting.key, {}).state == rpc_state::transport_failure);
}

void disposition_and_abort()
{
    std::uint8_t tx[k_stream_rpc_buffer_size];
    std::uint8_t rx[k_stream_rpc_buffer_size];
    stream_rpc_bridge bridge(77, tx, rx);
    pending_request entries[4];
    rpc_tracker tracker(bridge.sender(), entries);
    const auto first = tracker.submit(42, {});
    CHECK(first.status == rpc_status::ok);
    CHECK(bridge.tx_consume(bridge.tx_view().size()) == error::ok);
    const auto second = tracker.submit(42, {});
    CHECK(second.status == rpc_status::ok);
    CHECK(bridge.tx_consume(bridge.tx_view().size()) == error::ok);
    const auto reply_second = response(second.key, 2);
    const auto reply_first = response(first.key, 1);
    std::uint8_t joined[2 * k_stream_rpc_buffer_size];
    for (std::size_t i = 0; i < reply_second.size; ++i)
    {
        joined[i] = reply_second.bytes[i];
    }
    for (std::size_t i = 0; i < reply_first.size; ++i)
    {
        joined[reply_second.size + i] = reply_first.bytes[i];
    }
    const std::size_t total = reply_first.size + reply_second.size;
    const auto first_feed = bridge.feed(tracker, {joined, total}, total, 1);
    CHECK(first_feed.frames == 1 && first_feed.counts.completed == 1);
    CHECK(first_feed.consumed == reply_second.size);
    const auto second_feed =
        bridge.feed(tracker, {joined + first_feed.consumed, total - first_feed.consumed}, total, 2);
    CHECK(second_feed.frames == 1 && second_feed.counts.completed == 1);
    CHECK(bridge.feed(tracker, reply_first.view(), reply_first.size, 1).counts.duplicate_response ==
          1);
    CHECK(tracker.take(first.key, {}).remote_status == 1);
    CHECK(tracker.take(second.key, {}).remote_status == 2);
    CHECK(bridge.feed(tracker, reply_first.view(), reply_first.size, 1).counts.unknown_request ==
          1);

    const auto cancelled = tracker.submit(42, {});
    CHECK(cancelled.status == rpc_status::ok);
    CHECK(bridge.tx_consume(bridge.tx_view().size()) == error::ok);
    CHECK(tracker.cancel(cancelled.key) == rpc_status::ok);
    const auto cancelled_reply = response(cancelled.key, 0);
    CHECK(bridge.feed(tracker, cancelled_reply.view(), cancelled_reply.size, 1)
              .counts.late_response == 1);
    CHECK(tracker.take(cancelled.key, {}).state == rpc_state::cancelled);
    const auto timed = tracker.submit(42, {}, {true, 10});
    CHECK(timed.status == rpc_status::ok);
    CHECK(bridge.tx_consume(bridge.tx_view().size()) == error::ok);
    CHECK(tracker.expire(10) == rpc_status::ok);
    const auto timed_reply = response(timed.key, 0);
    CHECK(bridge.feed(tracker, timed_reply.view(), timed_reply.size, 1).counts.late_response == 1);
    CHECK(tracker.take(timed.key, {}).state == rpc_state::timed_out);

    const auto pending = tracker.submit(42, {});
    CHECK(pending.status == rpc_status::ok);
    CHECK(bridge.tx_consume(bridge.tx_view().size()) == error::ok);
    std::uint8_t oversized_response[k_rpc_response_capacity + 1]{};
    CHECK(tracker.accept_response(pending.key, 42, 0, oversized_response) ==
          rpc_status::invalid_argument);
    CHECK(tracker.poll(pending.key).status == rpc_status::pending);
    const auto wrong_kind = frame(wire_kind::request, pending.key, 42, {});
    CHECK(bridge.feed(tracker, wrong_kind.view(), wrong_kind.size, 1).counts.wrong_kind == 1);
    const auto wrong_generation = response({78, pending.key.id}, 0);
    CHECK(bridge.feed(tracker, wrong_generation.view(), wrong_generation.size, 1)
              .counts.stale_generation == 1);
    std::uint8_t short_status[3]{};
    const auto malformed = frame(wire_kind::response, pending.key, 42, short_status);
    CHECK(bridge.feed(tracker, malformed.view(), malformed.size, 1).counts.malformed_response == 1);
    const auto wrong_contract = response(pending.key, 0, {}, 43);
    auto fed = bridge.feed(tracker, wrong_contract.view(), wrong_contract.size, 1);
    CHECK(fed.counts.contract_mismatch == 1 &&
          fed.last_rpc_status == rpc_status::contract_mismatch);
    CHECK(tracker.poll(pending.key).status == rpc_status::pending);

    auto corrupted = response(pending.key, 0);
    corrupted.bytes[corrupted.size - 1] ^= 0x80;
    fed = bridge.feed(tracker, corrupted.view(), corrupted.size, 1);
    CHECK(fed.status == stream_rpc_status::ok && fed.counts.parser_rejections != 0);
    CHECK(fed.counts.completed == 0 && tracker.poll(pending.key).status == rpc_status::pending);
    const auto preserved = tracker.submit(42, {});
    CHECK(preserved.status == rpc_status::ok);
    CHECK(bridge.tx_consume(1) == error::ok);
    const std::uint8_t direct_data[1]{9};
    CHECK(tracker.accept_response(preserved.key, 42, 88, direct_data) == rpc_status::ok);
    const auto fragment = response(pending.key, 0);
    fed = bridge.feed(tracker, fragment.view().first(10), 10, 1);
    CHECK(fed.counts.completed == 0);
    CHECK(bridge.abort(tracker) == stream_rpc_status::ok);
    CHECK(bridge.generation() == 0 && bridge.tx_view().empty());
    CHECK(bridge.tx_consume(0) == error::closed);
    CHECK(bridge.feed(tracker, fragment.view(), fragment.size, 1).status ==
          stream_rpc_status::stopped);
    CHECK(tracker.take(pending.key, {}).state == rpc_state::transport_failure);
    std::uint8_t copied[1]{};
    const auto completion = tracker.take(preserved.key, copied);
    CHECK(completion.state == rpc_state::responded && completion.remote_status == 88 &&
          copied[0] == 9);
    CHECK(tracker.submit(42, {}).status == rpc_status::stopped);
    CHECK(bridge.abort(tracker) == stream_rpc_status::ok);
}
struct notification_state
{
    bool blocked{true};
    unsigned accepted{};
    const std::uint8_t *borrowed{};
};
notification_disposition receive_notification(void *context, std::uint32_t contract,
                                              std::span<const std::uint8_t> bytes) noexcept
{
    auto &state = *static_cast<notification_state *>(context);
    if (contract != 77)
    {
        return notification_disposition::rejected;
    }
    CHECK(bytes.size() == 64 && bytes.front() == 91 && bytes.back() == 53);
    if (state.blocked)
    {
        state.borrowed = bytes.data();
        return notification_disposition::backpressure;
    }
    CHECK(state.borrowed == bytes.data());
    ++state.accepted;
    return notification_disposition::accepted;
}
void notifications()
{
    std::uint8_t tx[100]{}, rx[100]{}, bytes[100]{}, payload[64]{};
    payload[0] = 91;
    payload[63] = 53;
    notification_state state;
    stream_rpc_bridge bridge(17, tx, rx, 64, {&state, receive_notification});
    pending_request entries[1];
    rpc_tracker tracker(bridge.sender(), entries);
    CHECK(bridge.notification_sender().send(17, 77, payload) == error::ok);
    CHECK(decode_wire(bridge.tx_view(), 64).metadata.kind == wire_kind::notification);
    CHECK(tracker.submit(42, {}).status == rpc_status::transport_rejected);
    CHECK(bridge.notification_sender().send(17, 77, {}) == error::full);
    CHECK(bridge.tx_consume(bridge.tx_view().size()) == error::ok);
    CHECK(bridge.notification_sender().send(18, 77, {}) == error::stale_generation);
    CHECK(bridge.notification_sender().send(17, 0, {}) == error::invalid_argument);
    const auto encoded = encode_wire({wire_kind::notification, 17, 0, 77}, payload, bytes, 64);
    CHECK(encoded.status == wire_status::ok);
    auto fed = bridge.feed(tracker, {bytes, encoded.size}, encoded.size, 1);
    CHECK(fed.status == stream_rpc_status::backpressure && fed.consumed == encoded.size &&
          fed.frames == 1);
    CHECK(fed.counts.notification_backpressure == 1 && state.accepted == 0);
    fed = bridge.feed(tracker, {bytes, encoded.size}, encoded.size, 1);
    CHECK(fed.status == stream_rpc_status::backpressure && fed.consumed == 0 &&
          state.accepted == 0);
    state.blocked = false;
    fed = bridge.feed(tracker, {}, 0, 1);
    CHECK(fed.status == stream_rpc_status::ok && fed.counts.notifications_accepted == 1 &&
          state.accepted == 1);
    for (const auto metadata : {wire_metadata{wire_kind::notification, 18, 0, 77},
                                wire_metadata{wire_kind::notification, 17, 1, 77},
                                wire_metadata{wire_kind::notification, 17, 0, 0},
                                wire_metadata{wire_kind::notification, 17, 0, 78}})
    {
        const auto size = encode_wire(metadata, {}, bytes, 64).size;
        fed = bridge.feed(tracker, {bytes, size}, size, 1);
        CHECK(fed.counts.stale_generation + fed.counts.malformed_notification +
                  fed.counts.notifications_rejected ==
              1);
    }
    CHECK(state.accepted == 1);
    CHECK(bridge.feed(tracker, {bytes, 10}, 10, 1).consumed == 10);
    CHECK(bridge.reset_rx() == stream_rpc_status::ok);
    CHECK(bridge.notification_sender().send(17, 77, payload) == error::ok);
    CHECK(bridge.reset_rx() == stream_rpc_status::ok && !bridge.tx_view().empty());
}

} // namespace

int main()
{
    notifications();
    bounds_and_tx();
    disposition_and_abort();
    std::printf("stream RPC bridge passed; object=%zu bytes, default TX/RX=%zu bytes each\n",
                sizeof(stream_rpc_bridge), k_stream_rpc_buffer_size);
}

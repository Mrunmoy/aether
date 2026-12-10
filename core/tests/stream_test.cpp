// SPDX-License-Identifier: MIT
#include "aether/core/stream.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace
{
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Stream check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
} // namespace

int main()
{
    using namespace aether::core;
    constexpr std::uint32_t max_payload = 128;
    const wire_metadata metadata{wire_kind::message, 1, 2, 3};
    const std::uint8_t payload[]{11, 22, 33};
    std::array<std::uint8_t, 39> frame{};
    CHECK(encode_wire(metadata, payload, frame, max_payload).status == wire_status::ok);
    for (std::size_t split = 0; split <= frame.size(); ++split)
    {
        std::uint8_t storage[k_wire_overhead + max_payload]{};
        stream_decoder decoder(storage, max_payload);
        CHECK(decoder.consume() == stream_status::no_frame);
        const auto first = decoder.feed(std::span(frame).first(split), split);
        CHECK(first.consumed == split);
        const auto second = decoder.feed(std::span(frame).subspan(split), frame.size());
        CHECK(second.status == stream_status::frame_ready);
        CHECK(second.consumed == frame.size() - split);
        CHECK(second.frame.payload.size() == 3);
        CHECK(second.frame.payload[0] == 11 && second.frame.payload[2] == 33);
        CHECK(second.frame.metadata.contract_id == 3);
        const auto blocked = decoder.feed(frame, frame.size());
        CHECK(blocked.status == stream_status::frame_ready && blocked.consumed == 0);
        CHECK(blocked.frame.payload.data() == second.frame.payload.data());
        CHECK(decoder.consume() == stream_status::progress);
        CHECK(decoder.buffered() == 0);
    }
    std::uint8_t storage[k_wire_overhead + max_payload]{};
    stream_decoder decoder(storage, max_payload);
    for (std::size_t i = 0; i < frame.size(); ++i)
    {
        const auto result = decoder.feed(std::span(frame).subspan(i), 1);
        CHECK(result.consumed == 1);
        CHECK(result.status ==
              (i + 1 == frame.size() ? stream_status::frame_ready : stream_status::progress));
    }
    CHECK(decoder.consume() == stream_status::progress);
    std::array<std::uint8_t, 78> concatenated{};
    for (std::size_t i = 0; i < frame.size(); ++i)
    {
        concatenated[i] = frame[i];
        concatenated[frame.size() + i] = frame[i];
    }
    const auto first = decoder.feed(concatenated, concatenated.size());
    CHECK(first.status == stream_status::frame_ready && first.consumed == frame.size());
    CHECK(decoder.consume() == stream_status::progress);
    const auto second =
        decoder.feed(std::span(concatenated).subspan(first.consumed), concatenated.size());
    CHECK(second.status == stream_status::frame_ready && second.consumed == frame.size());
    CHECK(decoder.reset() == stream_status::progress);

    const std::uint8_t noise[]{0, 255, 'A', 'A', 'T', 'A'};
    CHECK(decoder.feed(noise, sizeof(noise)).consumed == sizeof(noise));
    CHECK(decoder.feed(frame, frame.size()).status == stream_status::frame_ready);
    CHECK(decoder.reset() == stream_status::progress);
    auto corrupt = concatenated;
    corrupt[frame.size() - 1] ^= 1;
    const auto recovered = decoder.feed(corrupt, corrupt.size());
    CHECK(recovered.status == stream_status::frame_ready);
    CHECK(recovered.consumed == corrupt.size() && recovered.rejected == 1);
    CHECK(recovered.frame.payload[1] == 22);
    CHECK(decoder.reset() == stream_status::progress);

    // An invalid outer envelope can contain a complete valid candidate. Recovery
    // retains trailing bytes until explicit consume instead of overwriting a view.
    std::array<std::uint8_t, 77> outer{};
    std::array<std::uint8_t, 41> nested_payload{};
    for (std::size_t i = 0; i < frame.size(); ++i)
    {
        nested_payload[i] = frame[i];
    }
    CHECK(encode_wire(metadata, nested_payload, outer, max_payload).status == wire_status::ok);
    outer.back() ^= 1;
    const auto nested = decoder.feed(outer, outer.size());
    CHECK(nested.status == stream_status::frame_ready && nested.rejected == 1);
    CHECK(nested.frame.payload[0] == 11);
    CHECK(nested.consumed == outer.size());
    CHECK(decoder.consume() == stream_status::progress);
    CHECK(decoder.buffered() == 6);
    CHECK(decoder.feed(frame, frame.size()).status == stream_status::frame_ready);
    CHECK(decoder.reset() == stream_status::progress);

    // Timeout is a caller decision: reset discards the incomplete envelope.
    CHECK(decoder.feed(std::span(frame).first(35), 35).status == stream_status::progress);
    CHECK(decoder.buffered() == 35);
    CHECK(decoder.reset() == stream_status::progress);
    CHECK(decoder.buffered() == 0);
    CHECK(decoder.feed(frame, frame.size()).status == stream_status::frame_ready);
    CHECK(decoder.reset() == stream_status::progress);

    auto oversized = frame;
    for (std::size_t i = 28; i < 32; ++i)
    {
        oversized[i] = 255;
    }
    CHECK(decoder.feed(oversized, oversized.size()).rejected == 1);
    CHECK(decoder.feed(frame, frame.size()).status == stream_status::frame_ready);
    CHECK(decoder.reset() == stream_status::progress);
    auto unsupported = frame;
    unsupported[4] = 255;
    CHECK(decoder.feed(unsupported, unsupported.size()).rejected == 1);
    CHECK(decoder.feed(frame, 0).consumed == 0);
    CHECK(decoder.feed(frame, frame.size()).status == stream_status::frame_ready);
    CHECK(decoder.reset() == stream_status::progress);
    CHECK(decoder.feed(storage, 1).status == stream_status::invalid_argument);
    CHECK(decoder.buffered() == 0);

    stream_decoder invalid({}, 0);
    CHECK(invalid.feed(frame, frame.size()).status == stream_status::invalid_argument);
    CHECK(invalid.consume() == stream_status::invalid_argument);
    CHECK(invalid.reset() == stream_status::invalid_argument);
    std::uint8_t undersized[35]{};
    stream_decoder too_small(undersized, 0);
    CHECK(too_small.feed({}, 0).status == stream_status::invalid_argument);
    std::uint8_t minimum[36]{};
    stream_decoder empty_payload_decoder(minimum, 0);
    std::uint8_t empty_frame[36]{};
    CHECK(encode_wire(metadata, {}, empty_frame, 0).status == wire_status::ok);
    CHECK(empty_payload_decoder.feed(empty_frame, 36).status == stream_status::frame_ready);
    std::puts("stream checks passed");
}

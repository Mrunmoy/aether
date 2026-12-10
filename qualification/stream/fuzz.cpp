// SPDX-License-Identifier: MIT
#include <aether/stream.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace
{
constexpr std::size_t k_limit = 256;
constexpr std::size_t k_capacity = AETHER_WIRE_OVERHEAD + k_limit;
void check(bool condition)
{
    if (!condition)
        std::abort();
}
void verify_and_consume(aether_stream& parser, const aether_stream_result& result,
                        const std::uint8_t* storage)
{
    check(result.frame.status == AETHER_WIRE_OK);
    check(result.frame.payload == storage + AETHER_WIRE_HEADER_SIZE);
    check(result.frame.payload_size <= k_limit && result.frame.consumed <= k_capacity);
    std::uint8_t encoded[k_capacity]{};
    const auto rebuilt =
        aether_wire_encode(result.frame.metadata, result.frame.payload, result.frame.payload_size,
                           encoded, sizeof(encoded), k_limit);
    check(rebuilt.status == AETHER_WIRE_OK && rebuilt.size == result.frame.consumed);
    check(std::memcmp(encoded, storage, rebuilt.size) == 0);
    const auto blocked = aether_stream_feed(&parser, nullptr, 0, 0);
    check(blocked.status == AETHER_STREAM_FRAME_READY && blocked.consumed == 0);
    check(blocked.frame.payload == result.frame.payload);
    check(aether_stream_consume(&parser) == AETHER_STREAM_PROGRESS);
}
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (size > 4096)
        return 0;
    std::uint8_t storage[k_capacity]{};
    aether_stream parser{};
    check(aether_stream_init(&parser, storage, sizeof(storage), k_limit) == AETHER_STREAM_PROGRESS);
    std::size_t offset = 0;
    std::size_t steps = size + k_capacity + 1;
    while (offset < size)
    {
        check(steps != 0);
        --steps;
        const std::size_t desired = 1 + (data[offset] % 31U);
        const auto chunk = desired < size - offset ? desired : size - offset;
        const auto result = aether_stream_feed(&parser, data + offset, chunk, chunk);
        check(result.status != AETHER_STREAM_INVALID_ARGUMENT && result.consumed <= chunk);
        offset += result.consumed;
        if (result.status == AETHER_STREAM_FRAME_READY)
        {
            verify_and_consume(parser, result, storage);
        }
        else
        {
            check(result.consumed != 0);
        }
    }
    for (std::size_t i = 0; i <= k_capacity / AETHER_WIRE_OVERHEAD; ++i)
    {
        const auto result = aether_stream_feed(&parser, nullptr, 0, 0);
        if (result.status != AETHER_STREAM_FRAME_READY)
            break;
        verify_and_consume(parser, result, storage);
    }
    check(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
    check(aether_stream_buffered(&parser) == 0);
    return 0;
}

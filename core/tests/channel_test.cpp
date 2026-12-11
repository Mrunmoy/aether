// SPDX-License-Identifier: MIT
#include "aether/core/channel.hpp"

#include <cstdio>
#include <cstdlib>

namespace
{
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
} // namespace

int main()
{
    using aether::core::channel;
    using aether::core::error;
    using aether::core::message_slot;
    channel invalid({});
    CHECK(invalid.send(1, 1, {}) == error::invalid_argument);
    CHECK(invalid.receive(1, {}).status == error::invalid_argument);
    CHECK(invalid.close(1) == error::invalid_argument);
    CHECK(invalid.reopen() == error::invalid_argument);

    message_slot slots[1];
    channel single(slots);
    const std::uint64_t generation = single.generation();
    CHECK(single.capacity() == 1);
    CHECK(single.pending() == 0);
    CHECK(single.receive(generation, {}).status == error::empty);
    CHECK(single.reopen() == error::busy);
    std::uint8_t payload[64]{};
    for (std::size_t i = 0; i < sizeof(payload); ++i)
    {
        payload[i] = static_cast<std::uint8_t>(i);
    }
    CHECK(single.send(generation, 42, payload) == error::ok);
    CHECK(single.pending() == 1);
    CHECK(single.send(generation, 43, {}) == error::full);
    std::uint8_t small[1]{255};
    CHECK(single.receive(generation, small).status == error::insufficient_capacity);
    CHECK(small[0] == 255);
    CHECK(single.pending() == 1);
    CHECK(single.close(generation) == error::ok);
    CHECK(single.close(generation) == error::ok);
    CHECK(single.send(generation, 43, {}) == error::closed);
    CHECK(single.reopen() == error::busy);
    std::uint8_t output[64]{};
    auto received = single.receive(generation, output);
    CHECK(received.status == error::ok);
    CHECK(received.contract_id == 42);
    CHECK(received.size == 64);
    for (std::size_t i = 0; i < sizeof(payload); ++i)
    {
        CHECK(output[i] == payload[i]);
    }
    CHECK(single.receive(generation, output).status == error::closed);
    CHECK(single.reopen() == error::ok);
    CHECK(single.generation() == generation + 1);
    CHECK(single.send(generation, 1, {}) == error::stale_generation);
    CHECK(single.receive(generation, output).status == error::stale_generation);
    CHECK(single.close(generation) == error::stale_generation);
    const std::uint64_t current = single.generation();
    std::uint8_t oversized[65]{};
    CHECK(single.send(current, 1, oversized) == error::invalid_argument);
    CHECK(single.pending() == 0);
    CHECK(single.send(current, 7, {}) == error::ok);
    received = single.receive(current, {});
    CHECK(received.status == error::ok && received.size == 0 && received.contract_id == 7);

    // Repeated wrap exercises runtime capacity, FIFO order, full rejection,
    // independently owned contexts, and payload-copy lifetime.
    message_slot multiple_slots[3];
    channel multiple(multiple_slots);
    for (std::uint32_t round = 0; round < 10000; ++round)
    {
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            std::uint8_t value = static_cast<std::uint8_t>(i);
            CHECK(multiple.send(1, round * 3 + i, {&value, 1}) == error::ok);
            value = 255;
        }
        CHECK(multiple.send(1, 0, {}) == error::full);
        CHECK(single.pending() == 0);
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            received = multiple.receive(1, output);
            CHECK(received.status == error::ok);
            CHECK(received.contract_id == round * 3 + i);
            CHECK(received.size == 1 && output[0] == i);
        }
        CHECK(multiple.pending() == 0);
    }
    std::printf("channel tests passed; slot=%zu bytes, channel=%zu bytes\n", sizeof(message_slot),
                sizeof(channel));
}

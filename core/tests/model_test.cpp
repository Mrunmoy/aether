// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace aether::core;
std::uint64_t seed{};
std::size_t step{};
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "model failure line=%d seed=%llu step=%zu\n", line,
                     static_cast<unsigned long long>(seed), step);
        std::abort();
    }
}
#define CHECK(x) check((x), __LINE__)
std::uint64_t next(std::uint64_t &state)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}
void channel_model(std::size_t capacity)
{
    std::uint64_t rng = seed;
    std::array<message_slot, 7> slots{};
    channel subject({slots.data(), capacity});
    // Reference is a shifting FIFO, independent of the production ring indices.
    struct value { std::uint32_t contract{}; std::size_t size{}; std::array<std::uint8_t, 64> bytes{}; };
    std::array<value, 7> fifo{};
    std::size_t count = 0;
    bool closed = false;
    std::uint64_t generation = 1;
    for (step = 0; step < 50000; ++step)
    {
        const auto choice = next(rng);
        const bool stale = (choice % 11) == 0;
        const auto identity = stale ? generation - 1 : generation;
        switch ((choice >> 8) % 5)
        {
            case 0:
            case 1:
            {
                value item{};
                item.contract = static_cast<std::uint32_t>(next(rng));
                item.size = static_cast<std::size_t>(next(rng) % 65);
                for (auto &byte : item.bytes) byte = static_cast<std::uint8_t>(next(rng));
                const auto expected = stale ? error::stale_generation : closed ? error::closed :
                    count == capacity ? error::full : error::ok;
                CHECK(subject.send(identity, item.contract, {item.bytes.data(), item.size}) == expected);
                if (expected == error::ok) fifo[count++] = item;
                break;
            }
            case 2:
            {
                std::array<std::uint8_t, 64> output{};
                output.fill(0xa5);
                const auto size = static_cast<std::size_t>(next(rng) % 65);
                const auto expected = stale ? error::stale_generation : count == 0 ?
                    (closed ? error::closed : error::empty) : size < fifo[0].size ?
                    error::insufficient_capacity : error::ok;
                const auto result = subject.receive(identity, {output.data(), size});
                CHECK(result.status == expected);
                std::size_t copied = 0;
                if (expected == error::ok)
                {
                    CHECK(result.contract_id == fifo[0].contract && result.size == fifo[0].size);
                    copied = result.size;
                    for (std::size_t i = 0; i < copied; ++i) CHECK(output[i] == fifo[0].bytes[i]);
                    for (std::size_t i = 1; i < count; ++i) fifo[i - 1] = fifo[i];
                    --count;
                }
                for (std::size_t i = copied; i < output.size(); ++i) CHECK(output[i] == 0xa5);
                break;
            }
            case 3:
                CHECK(subject.close(identity) == (stale ? error::stale_generation : error::ok));
                if (!stale) closed = true;
                break;
            case 4:
            {
                const bool allowed = closed && count == 0;
                CHECK(subject.reopen() == (allowed ? error::ok : error::busy));
                if (allowed) { ++generation; closed = false; }
                break;
            }
        }
        CHECK(subject.pending() == count && subject.generation() == generation);
    }
}
void rpc_model()
{
    std::uint64_t rng = seed;
    message_slot outgoing_storage[1]{};
    channel outgoing(outgoing_storage);
    pending_request storage[5];
    rpc_tracker subject(outgoing, storage);
    struct record { request_key key{}; rpc_state state{rpc_state::vacant}; std::uint64_t deadline{}; };
    std::array<record, 5> records{};
    std::uint64_t tick = 0;
    const std::array<std::uint8_t, 3> answer{9, 8, 7};
    for (step = 0; step < 50000; ++step)
    {
        auto &entry = records[static_cast<std::size_t>(next(rng) % records.size())];
        switch (next(rng) % 6)
        {
            case 0:
            {
                record *free = nullptr;
                for (auto &item : records) if (item.state == rpc_state::vacant) { free = &item; break; }
                const auto deadline = tick + 1 + next(rng) % 20;
                const auto result = subject.submit(17, {}, {true, deadline});
                CHECK(result.status == (free ? rpc_status::ok : rpc_status::full));
                if (free)
                {
                    *free = {result.key, rpc_state::pending, deadline};
                    std::uint8_t bytes[64]{};
                    const auto sent = outgoing.receive(1, bytes);
                    CHECK(sent.status == error::ok && sent.contract_id == 17);
                    const auto decoded = decode_request({bytes, sent.size});
                    CHECK(decoded.status == rpc_status::ok && decoded.key.id == result.key.id);
                }
                break;
            }
            case 1:
                if (entry.state != rpc_state::vacant)
                {
                    const auto expected = entry.state == rpc_state::pending ? rpc_status::ok :
                        entry.state == rpc_state::responded ? rpc_status::duplicate_response : rpc_status::late_response;
                    CHECK(subject.accept_response(entry.key, 17, 23, answer) == expected);
                    if (expected == rpc_status::ok) entry.state = rpc_state::responded;
                }
                break;
            case 2:
                if (entry.state != rpc_state::vacant)
                {
                    CHECK(subject.cancel(entry.key) == rpc_status::ok);
                    if (entry.state == rpc_state::pending) entry.state = rpc_state::cancelled;
                }
                break;
            case 3:
                tick += 1 + next(rng) % 3;
                CHECK(subject.expire(tick) == rpc_status::ok);
                for (auto &item : records)
                    if (item.state == rpc_state::pending && item.deadline <= tick) item.state = rpc_state::timed_out;
                CHECK(subject.expire(tick - 1) == rpc_status::clock_regressed);
                break;
            case 4:
                if (entry.state != rpc_state::vacant)
                {
                    std::array<std::uint8_t, 4> output{0xa5, 0xa5, 0xa5, 0xa5};
                    const auto size = static_cast<std::size_t>(next(rng) % 5);
                    const auto expected = entry.state == rpc_state::pending ? rpc_status::pending :
                        entry.state == rpc_state::responded && size < answer.size() ? rpc_status::insufficient_capacity : rpc_status::ok;
                    const auto taken = subject.take(entry.key, {output.data(), size});
                    CHECK(taken.status == expected);
                    const bool copied = expected == rpc_status::ok && entry.state == rpc_state::responded;
                    for (std::size_t i = 0; i < output.size(); ++i)
                        CHECK(output[i] == (copied && i < answer.size() ? answer[i] : 0xa5));
                    if (expected == rpc_status::ok)
                    {
                        CHECK(taken.state == entry.state);
                        CHECK(subject.poll(entry.key).status == rpc_status::unknown_request);
                        entry.state = rpc_state::vacant;
                    }
                }
                break;
            case 5: break;
        }
        for (const auto &item : records)
        {
            if (item.state == rpc_state::vacant) continue;
            const auto observed = subject.poll(item.key);
            CHECK(observed.status == (item.state == rpc_state::pending ? rpc_status::pending : rpc_status::ok));
            CHECK(observed.state == item.state);
            CHECK(observed.size == (item.state == rpc_state::responded ? answer.size() : 0));
        }
    }
    subject.transport_failed();
    subject.shutdown();
    CHECK(subject.submit(17, {}).status == rpc_status::stopped);
    for (auto &item : records)
    {
        if (item.state == rpc_state::vacant) continue;
        const auto terminal = subject.poll(item.key);
        CHECK(terminal.state == (item.state == rpc_state::pending ? rpc_state::transport_failure : item.state));
    }
}
} // namespace
int main()
{
    for (const auto selected : {1ULL, 20261210ULL, 0x9e3779b97f4a7c15ULL, 0xffffffffffffffffULL})
    {
        seed = selected;
        channel_model(1);
        channel_model(7);
        rpc_model();
    }
    std::puts("Stateful model: four seeds, 600000 total channel/RPC transitions passed");
}

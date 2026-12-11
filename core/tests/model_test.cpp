// SPDX-License-Identifier: MIT
#include "aether/core/ownership.hpp"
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
std::uint64_t next(std::uint64_t& state)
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
    struct value
    {
        std::uint32_t contract{};
        std::size_t size{};
        std::array<std::uint8_t, 64> bytes{};
    };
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
                for (auto& byte : item.bytes)
                    byte = static_cast<std::uint8_t>(next(rng));
                const auto expected = stale               ? error::stale_generation
                                      : closed            ? error::closed
                                      : count == capacity ? error::full
                                                          : error::ok;
                CHECK(subject.send(identity, item.contract, {item.bytes.data(), item.size}) ==
                      expected);
                if (expected == error::ok)
                    fifo[count++] = item;
                break;
            }
            case 2:
            {
                std::array<std::uint8_t, 64> output{};
                output.fill(0xa5);
                const auto size = static_cast<std::size_t>(next(rng) % 65);
                const auto expected = stale        ? error::stale_generation
                                      : count == 0 ? (closed ? error::closed : error::empty)
                                      : size < fifo[0].size ? error::insufficient_capacity
                                                            : error::ok;
                const auto result = subject.receive(identity, {output.data(), size});
                CHECK(result.status == expected);
                std::size_t copied = 0;
                if (expected == error::ok)
                {
                    CHECK(result.contract_id == fifo[0].contract && result.size == fifo[0].size);
                    copied = result.size;
                    for (std::size_t i = 0; i < copied; ++i)
                        CHECK(output[i] == fifo[0].bytes[i]);
                    for (std::size_t i = 1; i < count; ++i)
                        fifo[i - 1] = fifo[i];
                    --count;
                }
                for (std::size_t i = copied; i < output.size(); ++i)
                    CHECK(output[i] == 0xa5);
                break;
            }
            case 3:
                CHECK(subject.close(identity) == (stale ? error::stale_generation : error::ok));
                if (!stale)
                    closed = true;
                break;
            case 4:
            {
                const bool allowed = closed && count == 0;
                CHECK(subject.reopen() == (allowed ? error::ok : error::busy));
                if (allowed)
                {
                    ++generation;
                    closed = false;
                }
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
    struct record
    {
        request_key key{};
        rpc_state state{rpc_state::vacant};
        std::uint64_t deadline{};
    };
    std::array<record, 5> records{};
    std::uint64_t tick = 0;
    const std::array<std::uint8_t, 3> answer{9, 8, 7};
    for (step = 0; step < 50000; ++step)
    {
        auto& entry = records[static_cast<std::size_t>(next(rng) % records.size())];
        switch (next(rng) % 6)
        {
            case 0:
            {
                record* free = nullptr;
                for (auto& item : records)
                    if (item.state == rpc_state::vacant)
                    {
                        free = &item;
                        break;
                    }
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
                    const auto expected = entry.state == rpc_state::pending ? rpc_status::ok
                                          : entry.state == rpc_state::responded
                                              ? rpc_status::duplicate_response
                                              : rpc_status::late_response;
                    CHECK(subject.accept_response(entry.key, 17, 23, answer) == expected);
                    if (expected == rpc_status::ok)
                        entry.state = rpc_state::responded;
                }
                break;
            case 2:
                if (entry.state != rpc_state::vacant)
                {
                    CHECK(subject.cancel(entry.key) == rpc_status::ok);
                    if (entry.state == rpc_state::pending)
                        entry.state = rpc_state::cancelled;
                }
                break;
            case 3:
                tick += 1 + next(rng) % 3;
                CHECK(subject.expire(tick) == rpc_status::ok);
                for (auto& item : records)
                    if (item.state == rpc_state::pending && item.deadline <= tick)
                        item.state = rpc_state::timed_out;
                CHECK(subject.expire(tick - 1) == rpc_status::clock_regressed);
                break;
            case 4:
                if (entry.state != rpc_state::vacant)
                {
                    std::array<std::uint8_t, 4> output{0xa5, 0xa5, 0xa5, 0xa5};
                    const auto size = static_cast<std::size_t>(next(rng) % 5);
                    const auto expected =
                        entry.state == rpc_state::pending ? rpc_status::pending
                        : entry.state == rpc_state::responded && size < answer.size()
                            ? rpc_status::insufficient_capacity
                            : rpc_status::ok;
                    const auto taken = subject.take(entry.key, {output.data(), size});
                    CHECK(taken.status == expected);
                    const bool copied =
                        expected == rpc_status::ok && entry.state == rpc_state::responded;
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
        for (const auto& item : records)
        {
            if (item.state == rpc_state::vacant)
                continue;
            const auto observed = subject.poll(item.key);
            CHECK(observed.status ==
                  (item.state == rpc_state::pending ? rpc_status::pending : rpc_status::ok));
            CHECK(observed.state == item.state);
            CHECK(observed.size == (item.state == rpc_state::responded ? answer.size() : 0));
        }
    }
    subject.transport_failed();
    subject.shutdown();
    CHECK(subject.submit(17, {}).status == rpc_status::stopped);
    for (auto& item : records)
    {
        if (item.state == rpc_state::vacant)
            continue;
        const auto terminal = subject.poll(item.key);
        CHECK(terminal.state ==
              (item.state == rpc_state::pending ? rpc_state::transport_failure : item.state));
    }
}

struct reclaim_model
{
    bool fail{};
    std::size_t attempts{}, completed{};
    static ownership_status authorize(void*, std::uint64_t, std::uint64_t, std::uint64_t,
                                      buffer_descriptor, ownership_operation) noexcept
    {
        return ownership_status::ok;
    }
    static ownership_status reclaim(void* context, buffer_descriptor) noexcept
    {
        auto& self = *static_cast<reclaim_model*>(context);
        ++self.attempts;
        if (self.fail)
            return ownership_status::busy;
        ++self.completed;
        return ownership_status::ok;
    }
};
void ownership_model()
{
    std::uint64_t rng = seed;
    resource_entry resources[3];
    lease_entry leases[8];
    reclaim_model callbacks;
    ownership_ledger subject(resources, leases,
                             {&callbacks, reclaim_model::authorize, reclaim_model::reclaim});
    struct resource
    {
        bool active{}, producer{};
        buffer_descriptor descriptor{};
    };
    struct lease
    {
        bool active{};
        lease_handle handle{};
        std::uint32_t resource_index{};
    };
    std::array<resource, 3> model{};
    std::array<lease, 8> borrows{};
    std::size_t registered = 0, reclaimed = 0;
    auto references = [&](std::size_t index)
    {
        std::size_t count = 0;
        for (const auto& item : borrows)
            if (item.active && item.resource_index == index)
                ++count;
        return count;
    };
    for (step = 0; step < 50000; ++step)
    {
        const auto index = static_cast<std::size_t>(next(rng) % model.size());
        auto& item = model[index];
        callbacks.fail = next(rng) % 4 == 0;
        auto retire = [&](resource& value)
        {
            if (value.producer || references(value.descriptor.index) != 0)
                return ownership_status::ok;
            if (callbacks.fail)
                return ownership_status::reclaim_failed;
            value.active = false;
            ++reclaimed;
            return ownership_status::ok;
        };
        switch (next(rng) % 6)
        {
            case 0:
            {
                bool available = false;
                for (const auto& value : model)
                    if (!value.active)
                        available = true;
                const auto created = subject.register_resource(1, 1, 256);
                CHECK(created.status ==
                      (available ? ownership_status::ok : ownership_status::full));
                if (available)
                {
                    CHECK(created.descriptor.index < model.size());
                    auto& target = model[created.descriptor.index];
                    CHECK(!target.active &&
                          created.descriptor.generation > target.descriptor.generation);
                    target = {true, true, created.descriptor};
                    ++registered;
                }
                break;
            }
            case 1:
                if (item.active)
                {
                    bool available = false;
                    for (const auto& value : borrows)
                        if (!value.active)
                            available = true;
                    auto range = item.descriptor;
                    range.offset = next(rng) % 257;
                    range.length = 256 - range.offset;
                    const auto borrowed = subject.borrow(1, 2, range);
                    CHECK(borrowed.status == (!item.producer ? ownership_status::producer_released
                                              : available    ? ownership_status::ok
                                                             : ownership_status::full));
                    if (borrowed.status == ownership_status::ok)
                    {
                        CHECK(borrowed.lease.index < borrows.size());
                        auto& target = borrows[borrowed.lease.index];
                        CHECK(!target.active &&
                              borrowed.lease.generation > target.handle.generation);
                        target = {true, borrowed.lease, static_cast<std::uint32_t>(index)};
                    }
                }
                break;
            case 2:
                if (item.active)
                {
                    auto expected = ownership_status::producer_released;
                    if (item.producer)
                    {
                        item.producer = false;
                        expected = retire(item);
                    }
                    CHECK(subject.release_producer(1, item.descriptor) == expected);
                }
                break;
            case 3:
            {
                auto& borrowed = borrows[static_cast<std::size_t>(next(rng) % borrows.size())];
                if (borrowed.active)
                {
                    borrowed.active = false;
                    const auto expected = retire(model[borrowed.resource_index]);
                    CHECK(subject.release_lease(2, borrowed.handle) == expected);
                    CHECK(subject.release_lease(2, borrowed.handle) ==
                          ownership_status::stale_handle);
                }
                break;
            }
            case 4:
                if (item.active)
                {
                    const auto expected = item.producer || references(index) != 0
                                              ? ownership_status::busy
                                              : retire(item);
                    CHECK(subject.retry_reclaim(1, item.descriptor) == expected);
                }
                break;
            case 5:
                if (item.active)
                {
                    const auto before = item.descriptor;
                    const auto expected = !item.producer ? ownership_status::producer_released
                                          : references(index) != 0 ? ownership_status::busy
                                                                   : ownership_status::ok;
                    const auto moved = subject.transfer_producer(1, 3, before);
                    CHECK(moved.status == expected);
                    if (expected == ownership_status::ok)
                    {
                        CHECK(moved.descriptor.generation > before.generation);
                        item.descriptor = moved.descriptor;
                        CHECK(subject.release_producer(1, before) ==
                              ownership_status::stale_handle);
                    }
                }
                break;
        }
        ownership_counts expected{};
        for (std::size_t i = 0; i < model.size(); ++i)
        {
            if (!model[i].active)
            {
                CHECK(references(i) == 0);
                continue;
            }
            ++expected.resources;
            expected.producers += model[i].producer ? 1U : 0U;
            expected.leases += references(i);
            expected.pending_reclaims += !model[i].producer && references(i) == 0 ? 1U : 0U;
        }
        const auto actual = subject.counts();
        CHECK(actual.resources == expected.resources && actual.producers == expected.producers);
        CHECK(actual.leases == expected.leases &&
              actual.pending_reclaims == expected.pending_reclaims);
        CHECK(registered == reclaimed + actual.resources && callbacks.completed == reclaimed);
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
        ownership_model();
    }
    std::puts("Stateful model: four seeds, 800000 total channel/RPC/ownership transitions passed");
}

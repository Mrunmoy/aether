// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"
#include "aether/transports/shared_sender.hpp"

#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sched.h>
#include <signal.h>

namespace
{
using namespace aether::core;
using namespace aether::transports;
using clock_type = std::chrono::steady_clock;
constexpr std::uint32_t k_batches = 1000;
constexpr std::uint32_t k_pending = 16;
constexpr std::uint64_t k_request_generation = 17;
constexpr std::uint64_t k_response_generation = 29;
constexpr std::uint32_t k_contract = 0x5500;

void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Process RPC check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

void put32(std::uint8_t* output, std::uint32_t value)
{
    for (std::size_t i = 0; i < 4; ++i)
    {
        output[i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
}

void make_payload(std::uint8_t* output, std::uint32_t batch, std::uint32_t index)
{
    put32(output, batch);
    put32(output + 4, index);
}

void wait_closed(shared_channel& incoming, clock_type::time_point deadline)
{
    while (true)
    {
        CHECK(clock_type::now() < deadline);
        const auto result = incoming.receive({});
        if (result.status == shared_status::closed)
        {
            return;
        }
        CHECK(result.status == shared_status::empty);
        CHECK(::sched_yield() == 0);
    }
}

void server(std::span<std::byte> request_region, std::span<std::byte> response_region)
{
    shared_channel incoming;
    shared_channel outgoing;
    CHECK(incoming.attach(request_region, k_request_generation) == shared_status::ok);
    CHECK(outgoing.attach(response_region, k_response_generation) == shared_status::ok);
    const auto deadline = clock_type::now() + std::chrono::seconds(20);
    request_key keys[k_pending]{};
    std::uint64_t requests = 0;
    std::uint64_t responses = 0;
    for (std::uint32_t batch = 0; batch < k_batches; ++batch)
    {
        for (std::uint32_t index = 0; index < k_pending;)
        {
            CHECK(clock_type::now() < deadline);
            std::uint8_t frame[64]{};
            const auto received = incoming.receive(frame);
            if (received.status == shared_status::empty)
            {
                CHECK(::sched_yield() == 0);
                continue;
            }
            CHECK(received.status == shared_status::ok &&
                  received.contract_id == k_contract + index);
            const auto decoded = decode_request({frame, received.size});
            CHECK(decoded.status == rpc_status::ok && decoded.payload.size() == 8);
            CHECK(decoded.key.generation == k_request_generation);
            CHECK(decoded.key.id == static_cast<std::uint64_t>(batch) * k_pending + index + 1);
            std::uint8_t expected[8]{};
            make_payload(expected, batch, index);
            CHECK(std::memcmp(decoded.payload.data(), expected, 8) == 0);
            keys[index] = decoded.key;
            ++index;
            ++requests;
        }
        for (std::uint32_t remaining = k_pending; remaining != 0;)
        {
            CHECK(clock_type::now() < deadline);
            const auto index = remaining - 1;
            std::uint8_t payload[8]{};
            make_payload(payload, batch + 1, index + 100);
            const auto status =
                send_response(as_sender(outgoing), k_response_generation, k_contract + index,
                              keys[index], index + 100, payload);
            if (status == error::full)
            {
                CHECK(::sched_yield() == 0);
                continue;
            }
            CHECK(status == error::ok);
            --remaining;
            ++responses;
        }
    }
    CHECK(outgoing.shutdown() == shared_status::ok);
    wait_closed(incoming, deadline);
    CHECK(requests == static_cast<std::uint64_t>(k_batches) * k_pending && requests == responses);
    std::printf("process RPC server: requests=%llu responses=%llu reverse-order batches=%u\n",
                static_cast<unsigned long long>(requests),
                static_cast<unsigned long long>(responses), k_batches);
    std::fflush(stdout);
}

void client(std::span<std::byte> request_region, std::span<std::byte> response_region)
{
    shared_channel outgoing;
    shared_channel incoming;
    CHECK(outgoing.attach(request_region, k_request_generation) == shared_status::ok);
    CHECK(incoming.attach(response_region, k_response_generation) == shared_status::ok);
    pending_request entries[k_pending];
    rpc_tracker tracker(as_sender(outgoing), entries);
    const auto deadline = clock_type::now() + std::chrono::seconds(20);
    std::uint64_t accepted = 0;
    std::uint64_t responded = 0;
    std::uint64_t cancelled = 0;
    std::uint64_t expired = 0;
    std::uint64_t late = 0;
    for (std::uint32_t batch = 0; batch < k_batches; ++batch)
    {
        request_key keys[k_pending]{};
        for (std::uint32_t index = 0; index < k_pending; ++index)
        {
            CHECK(clock_type::now() < deadline);
            std::uint8_t payload[8]{};
            make_payload(payload, batch, index);
            const rpc_deadline expiry{index == 2 || index == 3,
                                      static_cast<std::uint64_t>(batch) + 1};
            const auto submission = tracker.submit(k_contract + index, payload, expiry);
            CHECK(submission.status == rpc_status::ok);
            keys[index] = submission.key;
            ++accepted;
        }
        CHECK(tracker.submit(k_contract, {}).status == rpc_status::full);
        CHECK(tracker.cancel(keys[0]) == rpc_status::ok);
        CHECK(tracker.cancel(keys[1]) == rpc_status::ok);
        CHECK(tracker.expire(static_cast<std::uint64_t>(batch) + 1) == rpc_status::ok);
        for (std::uint32_t received = 0; received < k_pending;)
        {
            CHECK(clock_type::now() < deadline);
            std::uint8_t frame[64]{};
            const auto result = incoming.receive(frame);
            if (result.status == shared_status::empty)
            {
                CHECK(::sched_yield() == 0);
                continue;
            }
            const auto index = k_pending - received - 1;
            CHECK(result.status == shared_status::ok && result.contract_id == k_contract + index);
            const auto status = tracker.accept_response(result.contract_id, {frame, result.size});
            if (index < 4)
            {
                CHECK(status == rpc_status::late_response);
                ++late;
            }
            else
            {
                CHECK(status == rpc_status::ok);
            }
            ++received;
        }
        for (std::uint32_t index = 0; index < k_pending; ++index)
        {
            std::uint8_t payload[8]{};
            const auto completion = tracker.take(keys[index], payload);
            CHECK(completion.status == rpc_status::ok);
            if (index < 2)
            {
                CHECK(completion.state == rpc_state::cancelled && completion.size == 0);
                ++cancelled;
            }
            else if (index < 4)
            {
                CHECK(completion.state == rpc_state::timed_out && completion.size == 0);
                ++expired;
            }
            else
            {
                CHECK(completion.state == rpc_state::responded && completion.size == 8);
                CHECK(completion.remote_status == index + 100);
                std::uint8_t expected[8]{};
                make_payload(expected, batch + 1, index + 100);
                CHECK(std::memcmp(payload, expected, 8) == 0);
                ++responded;
            }
            CHECK(tracker.poll(keys[index]).status == rpc_status::unknown_request);
        }
    }
    tracker.shutdown();
    CHECK(tracker.submit(k_contract, {}).status == rpc_status::stopped);
    CHECK(outgoing.shutdown() == shared_status::ok);
    wait_closed(incoming, deadline);
    CHECK(accepted == static_cast<std::uint64_t>(k_batches) * k_pending);
    CHECK(responded == static_cast<std::uint64_t>(k_batches) * 12);
    CHECK(cancelled == static_cast<std::uint64_t>(k_batches) * 2);
    CHECK(expired == static_cast<std::uint64_t>(k_batches) * 2);
    CHECK(accepted == responded + cancelled + expired && late == cancelled + expired);
    std::printf(
        "process RPC client: accepted=%llu responded=%llu cancelled=%llu expired=%llu late=%llu\n",
        static_cast<unsigned long long>(accepted), static_cast<unsigned long long>(responded),
        static_cast<unsigned long long>(cancelled), static_cast<unsigned long long>(expired),
        static_cast<unsigned long long>(late));
    std::fflush(stdout);
}
} // namespace

int main()
{
    ::alarm(50);
    const auto required = shared_region_size(k_pending);
    CHECK(required.status == shared_status::ok);
    const auto page_value = ::sysconf(_SC_PAGESIZE);
    CHECK(page_value > 0);
    const auto page = static_cast<std::size_t>(page_value);
    const auto stride = ((required.bytes + page - 1) / page) * page;
    const auto total = stride * 2;
    char path[] = "/tmp/aether-process-rpc-XXXXXX";
    const int descriptor = ::mkstemp(path);
    CHECK(descriptor >= 0);
    CHECK(::unlink(path) == 0);
    CHECK(::ftruncate(descriptor, static_cast<off_t>(total)) == 0);
    auto* mapping = static_cast<std::byte*>(
        ::mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0));
    CHECK(mapping != MAP_FAILED);
    CHECK(initialize_shared_region({mapping, required.bytes}, k_pending, k_request_generation) ==
          shared_status::ok);
    CHECK(initialize_shared_region({mapping + stride, required.bytes}, k_pending,
                                   k_response_generation) == shared_status::ok);
    const pid_t child = ::fork();
    CHECK(child >= 0);
    if (child == 0)
    {
        ::alarm(25);
        auto* alternate = static_cast<std::byte*>(
            ::mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0));
        CHECK(alternate != MAP_FAILED && alternate != mapping);
        CHECK(::munmap(mapping, total) == 0);
        server({alternate, required.bytes}, {alternate + stride, required.bytes});
        CHECK(::munmap(alternate, total) == 0);
        CHECK(::close(descriptor) == 0);
        ::_exit(0);
    }
    client({mapping, required.bytes}, {mapping + stride, required.bytes});
    int status = 0;
    CHECK(::waitpid(child, &status, 0) == child);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(::munmap(mapping, total) == 0);
    CHECK(::close(descriptor) == 0);
    std::puts("cross-process async RPC passed without staging channels or receiver threads");
}

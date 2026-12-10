// SPDX-License-Identifier: MIT
#include "aether/transports/shared_memory.hpp"

#include <poll.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sched.h>
#include <signal.h>

namespace
{
using namespace aether::transports;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Shared-memory check failed at line %d (errno=%d)\n", line, errno);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
using clock_type = std::chrono::steady_clock;

void bounded_checks()
{
    CHECK(shared_region_size(0).status == shared_status::invalid_argument);
    CHECK(shared_region_size(3).status == shared_status::invalid_argument);
    CHECK(shared_region_size(0xffffffffU).status == shared_status::invalid_argument);
    const auto bytes = shared_region_size(1);
    CHECK(bytes.status == shared_status::ok);
    alignas(k_shared_alignment) std::byte storage[1024]{};
    CHECK(initialize_shared_region(storage, 1, 0) == shared_status::invalid_argument);
    CHECK(initialize_shared_region(std::span(storage).subspan(1), 1, 1) ==
          shared_status::invalid_argument);
    CHECK(initialize_shared_region(std::span(storage).first(bytes.bytes - 1), 1, 1) ==
          shared_status::insufficient_capacity);
    CHECK(initialize_shared_region(storage, 1, 1) == shared_status::ok);
    shared_channel producer;
    shared_channel consumer;
    CHECK(producer.send(1, {}) == shared_status::invalid_argument);
    CHECK(producer.shutdown() == shared_status::invalid_argument);
    CHECK(consumer.receive({}).status == shared_status::invalid_argument);
    CHECK(producer.attach(std::span(storage).first(bytes.bytes - 1), 1) ==
          shared_status::insufficient_capacity);
    CHECK(producer.attach(storage, 2) == shared_status::stale_generation);
    CHECK(producer.attach(storage, 1) == shared_status::ok);
    CHECK(consumer.attach(storage, 1) == shared_status::ok);
    CHECK(producer.capacity() == 1 && producer.generation() == 1);
    CHECK(consumer.receive({}).status == shared_status::empty);
    std::uint8_t payload[64]{};
    for (std::size_t i = 0; i < 64; ++i)
    {
        payload[i] = static_cast<std::uint8_t>(i);
    }
    std::uint8_t oversized[65]{};
    CHECK(producer.send(1, oversized) == shared_status::invalid_argument);
    CHECK(producer.send(7, payload) == shared_status::ok);
    CHECK(producer.send(8, {}) == shared_status::full);
    CHECK(consumer.receive({}).status == shared_status::insufficient_capacity);
    CHECK(producer.shutdown() == shared_status::ok);
    CHECK(producer.send(8, {}) == shared_status::closed);
    std::uint8_t output[64]{};
    const auto message = consumer.receive(output);
    CHECK(message.status == shared_status::ok && message.contract_id == 7 && message.size == 64);
    CHECK(std::memcmp(payload, output, 64) == 0);
    CHECK(consumer.receive(output).status == shared_status::closed);
    CHECK(producer.shutdown() == shared_status::ok);
    alignas(k_shared_alignment) std::byte incompatible[1024]{};
    CHECK(initialize_shared_region(incompatible, 1, 1) == shared_status::ok);
    // Select an unsupported layout version before any view attaches.
    const std::uint32_t unsupported_version = 2;
    std::memcpy(incompatible + sizeof(std::uint32_t), &unsupported_version,
                sizeof(unsupported_version));
    shared_channel incompatible_view;
    CHECK(incompatible_view.attach(incompatible, 1) == shared_status::invalid_layout);
    CHECK(incompatible_view.attach(std::span(incompatible).subspan(1), 1) ==
          shared_status::invalid_argument);
    std::printf("capacity-one region=%zu bytes\n", bytes.bytes);
}

void make_payload(std::uint8_t* output, std::uint32_t sequence, std::uint8_t salt)
{
    for (std::size_t i = 0; i < 16; ++i)
    {
        output[i] = static_cast<std::uint8_t>((sequence >> ((i % 4) * 8)) ^ salt ^ i);
    }
}

void exchange(std::span<std::byte> outbound, std::span<std::byte> inbound, std::uint8_t local_salt,
              std::uint8_t remote_salt)
{
    shared_channel producer;
    shared_channel consumer;
    CHECK(producer.attach(outbound, 1) == shared_status::ok);
    CHECK(consumer.attach(inbound, 1) == shared_status::ok);
    constexpr std::uint32_t target = 100000;
    std::uint32_t sent = 0;
    std::uint32_t received = 0;
    std::uint64_t checksum = 0;
    std::uint64_t expected_checksum = 0;
    std::uint64_t full = 0;
    bool closed = false;
    const auto deadline = clock_type::now() + std::chrono::seconds(20);
    while (sent != target || received != target)
    {
        CHECK(clock_type::now() < deadline);
        bool progressed = false;
        if (sent != target)
        {
            std::uint8_t payload[16]{};
            make_payload(payload, sent, local_salt);
            const auto status = producer.send(sent, payload);
            if (status == shared_status::ok)
            {
                ++sent;
                progressed = true;
            }
            else
            {
                CHECK(status == shared_status::full);
                ++full;
            }
        }
        if (sent == target && !closed)
        {
            CHECK(producer.shutdown() == shared_status::ok);
            closed = true;
        }
        if (received != target)
        {
            std::uint8_t payload[64]{};
            const auto result = consumer.receive(payload);
            if (result.status == shared_status::ok)
            {
                CHECK(result.contract_id == received && result.size == 16);
                std::uint8_t expected[16]{};
                make_payload(expected, received, remote_salt);
                CHECK(std::memcmp(payload, expected, 16) == 0);
                for (std::size_t i = 0; i < 16; ++i)
                {
                    checksum += payload[i];
                    expected_checksum += expected[i];
                }
                ++received;
                progressed = true;
            }
            else
            {
                CHECK(result.status == shared_status::empty);
            }
        }
        if (!progressed)
        {
            CHECK(::sched_yield() == 0);
        }
    }
    while (true)
    {
        CHECK(clock_type::now() < deadline);
        const auto result = consumer.receive({});
        if (result.status == shared_status::closed)
        {
            break;
        }
        CHECK(result.status == shared_status::empty);
        CHECK(::sched_yield() == 0);
    }
    CHECK(checksum == expected_checksum);
    std::printf("pid=%ld sent=%u received=%u full_rejections=%llu checksum=%llu\n",
                static_cast<long>(::getpid()), sent, received,
                static_cast<unsigned long long>(full), static_cast<unsigned long long>(checksum));
    std::fflush(stdout);
}
} // namespace

int main()
{
    ::alarm(50);
    bounded_checks();
    const auto region = shared_region_size(16);
    CHECK(region.status == shared_status::ok);
    const long page_result = ::sysconf(_SC_PAGESIZE);
    CHECK(page_result > 0);
    const auto page = static_cast<std::size_t>(page_result);
    const auto stride = ((region.bytes + page - 1) / page) * page;
    const auto total = stride * 2;
    char path[] = "/tmp/aether-shared-XXXXXX";
    const int descriptor = ::mkstemp(path);
    CHECK(descriptor >= 0);
    CHECK(::unlink(path) == 0);
    CHECK(::ftruncate(descriptor, static_cast<off_t>(total)) == 0);
    auto* mapping = static_cast<std::byte*>(
        ::mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0));
    CHECK(mapping != MAP_FAILED);
    CHECK(initialize_shared_region({mapping, region.bytes}, 16, 1) == shared_status::ok);
    CHECK(initialize_shared_region({mapping + stride, region.bytes}, 16, 1) == shared_status::ok);
    std::fflush(stdout);
    const pid_t child = ::fork();
    CHECK(child >= 0);
    if (child == 0)
    {
        ::alarm(25);
        auto* different = static_cast<std::byte*>(
            ::mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0));
        CHECK(different != MAP_FAILED && different != mapping);
        CHECK(::munmap(mapping, total) == 0);
        exchange({different + stride, region.bytes}, {different, region.bytes}, 0x55, 0xaa);
        CHECK(::munmap(different, total) == 0);
        CHECK(::close(descriptor) == 0);
        ::_exit(0);
    }
    exchange({mapping, region.bytes}, {mapping + stride, region.bytes}, 0xaa, 0x55);
    int child_status = 0;
    CHECK(::waitpid(child, &child_status, 0) == child);
    CHECK(WIFEXITED(child_status) && WEXITSTATUS(child_status) == 0);

    // Rebuild only after every process has stopped using the old generation.
    CHECK(initialize_shared_region({mapping, region.bytes}, 16, 2) == shared_status::ok);
    int ready_pipe[2]{};
    CHECK(::pipe(ready_pipe) == 0);
    std::fflush(stdout);
    const pid_t terminated = ::fork();
    CHECK(terminated >= 0);
    if (terminated == 0)
    {
        ::alarm(10);
        CHECK(::close(ready_pipe[0]) == 0);
        shared_channel producer;
        CHECK(producer.attach({mapping, region.bytes}, 2) == shared_status::ok);
        CHECK(producer.send(99, {}) == shared_status::ok);
        const char ready = 'r';
        CHECK(::write(ready_pipe[1], &ready, 1) == 1);
        for (;;)
        {
            ::pause();
        }
    }
    CHECK(::close(ready_pipe[1]) == 0);
    pollfd readiness{ready_pipe[0], POLLIN, 0};
    CHECK(::poll(&readiness, 1, 5000) == 1 && (readiness.revents & POLLIN) != 0);
    char ready = 0;
    CHECK(::read(ready_pipe[0], &ready, 1) == 1 && ready == 'r');
    CHECK(::close(ready_pipe[0]) == 0);
    CHECK(::kill(terminated, SIGKILL) == 0);
    CHECK(::waitpid(terminated, &child_status, 0) == terminated);
    CHECK(WIFSIGNALED(child_status) && WTERMSIG(child_status) == SIGKILL);
    CHECK(initialize_shared_region({mapping, region.bytes}, 16, 3) == shared_status::ok);
    {
        shared_channel replacement;
        CHECK(replacement.attach({mapping, region.bytes}, 2) == shared_status::stale_generation);
        CHECK(replacement.attach({mapping, region.bytes}, 3) == shared_status::ok);
        CHECK(replacement.receive({}).status == shared_status::empty);
        CHECK(replacement.send(123, {}) == shared_status::ok);
        const auto result = replacement.receive({});
        CHECK(result.status == shared_status::ok && result.contract_id == 123);
        CHECK(replacement.shutdown() == shared_status::ok);
        CHECK(replacement.receive({}).status == shared_status::closed);
    }
    CHECK(::munmap(mapping, total) == 0);
    CHECK(::close(descriptor) == 0);
    std::printf(
        "shared-memory process tests passed; capacity=16 region=%zu bytes; generation rebuild=3\n",
        region.bytes);
}

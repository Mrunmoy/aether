// SPDX-License-Identifier: MIT
#include "aether/transports/shared_memory.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace
{
using namespace aether::transports;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Thread publication check failed at line %d\n", line);
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)
constexpr std::uint32_t k_messages = 100000;

void exercise(std::uint32_t capacity)
{
    alignas(k_shared_alignment) std::array<std::byte, 2048> storage{};
    CHECK(initialize_shared_region(storage, capacity, 1) == shared_status::ok);
    shared_channel producer;
    shared_channel consumer;
    CHECK(producer.attach(storage, 1) == shared_status::ok);
    CHECK(consumer.attach(storage, 1) == shared_status::ok);
    std::thread writer(
        [&]
        {
            for (std::uint32_t sequence = 0; sequence < k_messages; ++sequence)
            {
                std::array<std::uint8_t, k_shared_payload_capacity> bytes{};
                for (std::size_t i = 0; i < bytes.size(); ++i)
                {
                    bytes[i] = static_cast<std::uint8_t>(sequence + i);
                }
                shared_status result;
                do
                {
                    result = producer.send(sequence, bytes);
                    if (result == shared_status::full)
                    {
                        std::this_thread::yield();
                    }
                } while (result == shared_status::full);
                CHECK(result == shared_status::ok);
            }
            CHECK(producer.shutdown() == shared_status::ok);
        });
    std::uint32_t received = 0;
    for (;;)
    {
        std::array<std::uint8_t, k_shared_payload_capacity> bytes{};
        const auto result = consumer.receive(bytes);
        if (result.status == shared_status::empty)
        {
            std::this_thread::yield();
            continue;
        }
        if (result.status == shared_status::closed)
        {
            break;
        }
        CHECK(result.status == shared_status::ok);
        CHECK(result.contract_id == received && result.size == bytes.size());
        for (std::size_t i = 0; i < bytes.size(); ++i)
        {
            CHECK(bytes[i] == static_cast<std::uint8_t>(received + i));
        }
        ++received;
    }
    writer.join();
    CHECK(received == k_messages);
}
} // namespace

int main()
{
    exercise(1);
    exercise(16);
    std::puts("Threaded SPSC publication and concurrent close/drain passed: 200000 messages");
}

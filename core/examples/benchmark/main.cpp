// SPDX-License-Identifier: MIT
#include "aether/core/channel.hpp"
#include "aether/core/endpoints.hpp"
#include "aether/core/ownership.hpp"
#include "aether/core/pubsub.hpp"
#include "aether/core/rpc.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace
{
constexpr std::size_t k_samples = 1000;
constexpr std::size_t k_batch = 64;

struct fixture
{
    aether::core::message_slot slot[1];
    aether::core::channel channel{slot};
    std::uint8_t input[64]{};
    std::uint8_t output[64]{};
};

bool direct_copy(fixture& state)
{
    for (unsigned i = 0; i < 64; ++i)
    {
        state.output[i] = state.input[i];
    }
    return true;
}

bool channel_cycle(fixture& state)
{
    using aether::core::error;
    if (state.channel.send(1, 7, state.input) != error::ok)
    {
        return false;
    }
    const auto received = state.channel.receive(1, state.output);
    return received.status == error::ok && received.contract_id == 7 && received.size == 64;
}

void measure(const char* name, bool (*operation)(fixture&))
{
    fixture state;
    std::array<std::uint64_t, k_samples> durations{};
    for (unsigned i = 0; i < 64; ++i)
    {
        state.input[i] = static_cast<std::uint8_t>(i);
    }
    for (unsigned i = 0; i < 1000; ++i)
    {
        if (!operation(state))
        {
            std::abort();
        }
    }
    std::uint64_t checksum = 0;
    for (std::size_t sample = 0; sample < k_samples; ++sample)
    {
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < k_batch; ++i)
        {
            state.input[0] = static_cast<std::uint8_t>(i);
            if (!operation(state))
            {
                std::abort();
            }
            checksum += state.output[0];
        }
        const auto elapsed = std::chrono::steady_clock::now() - start;
        durations[sample] = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count());
        for (unsigned i = 0; i < 64; ++i)
        {
            if (state.output[i] != state.input[i])
            {
                std::abort();
            }
        }
        std::printf("%s,%zu,%zu,%llu\n", name, sample, k_batch,
                    static_cast<unsigned long long>(durations[sample]));
    }
    if (checksum != k_samples * k_batch * (k_batch - 1) / 2)
    {
        std::abort();
    }
    std::sort(durations.begin(), durations.end());
    std::fprintf(stderr, "%s batch-average ns/op: p50=%.2f p95=%.2f p99=%.2f max=%.2f\n", name,
                 static_cast<double>(durations[499]) / k_batch,
                 static_cast<double>(durations[949]) / k_batch,
                 static_cast<double>(durations[989]) / k_batch,
                 static_cast<double>(durations[999]) / k_batch);
}
} // namespace

int main()
{
    using namespace aether::core;
    std::fprintf(stderr,
                 "ABI bytes: channel=%zu slot=%zu endpoint=%zu registry=%zu pending=%zu "
                 "tracker=%zu subscription=%zu resource=%zu lease=%zu\n",
                 sizeof(channel), sizeof(message_slot), sizeof(endpoint_entry),
                 sizeof(endpoint_registry), sizeof(pending_request), sizeof(rpc_tracker),
                 sizeof(subscription_entry), sizeof(resource_entry), sizeof(lease_entry));
    std::puts("workload,sample,operations,batch_nanoseconds");
    measure("direct_copy_64", direct_copy);
    measure("channel_cycle_64_capacity_1", channel_cycle);
}

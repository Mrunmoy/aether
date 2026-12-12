// SPDX-License-Identifier: MIT
#include "workload.hpp"

#include <cstdio>
#include <cstdlib>
using namespace aether::qualification::h743;
int main()
{
    struct context
    {
        unsigned signals[2]{};
        std::uint32_t cycles{0xffffffe0U};
    } data;
    auto& signals = data.signals;
    mixed_workload work({&data, [](void* p, role r) noexcept
                         { ++static_cast<context*>(p)->signals[static_cast<unsigned>(r)]; },
                         [](void* p) noexcept
                         {
                             auto& c = static_cast<context*>(p)->cycles;
                             c += 7;
                             return c;
                         }});
    std::uint64_t tick = 100;
    for (unsigned steps = 0; steps < 100000 && work.snapshot().rounds < 1000; ++steps)
    {
        // Deliberately vary actor progress; callbacks only signal, never reenter.
        const role actor = (steps % 5 == 0 || steps % 5 == 2) ? role::client : role::server;
        if (!work.step(actor, tick))
        {
            std::fprintf(stderr, "fault=%u rounds=%llu\n", work.snapshot().fault_line,
                         static_cast<unsigned long long>(work.snapshot().rounds));
            return 1;
        }
        if (steps % 3 == 0)
            ++tick;
    }
    if (work.snapshot().rounds != 1000 || !work.finish())
    {
        std::fprintf(stderr, "finish fault=%u rounds=%llu\n", work.snapshot().fault_line,
                     static_cast<unsigned long long>(work.snapshot().rounds));
        std::fprintf(stderr, "borrow=%llu releases=%llu\n",
                     (unsigned long long)work.snapshot().borrows,
                     (unsigned long long)work.snapshot().lease_releases);
        return 2;
    }
    const auto stats = work.snapshot();
    if (!signals[0] || !signals[1] || stats.handlers != 4000 || stats.response_retries != 1000)
        return 3;
    const auto timing = work.timings();
    if (timing.rpc_count != 2000 || timing.fanout_count != 2000 || !timing.rpc_cycles ||
        !timing.fanout_cycles || work.rpc_samples().size() != 128 ||
        work.fanout_samples().size() != 128)
        return 5;
    const auto total = [](std::span<const std::uint64_t> bins)
    {
        std::uint64_t count = 0;
        for (const auto value : bins)
            count += value;
        return count;
    };
    if (total(work.rpc_tick_histogram()) != 2000 ||
        total(work.fanout_cycle_histogram(false)) != 1000 ||
        total(work.fanout_cycle_histogram(true)) != 1000 ||
        work.fanout_cycle_histogram(false)[3] != 1000 ||
        work.fanout_cycle_histogram(true)[3] != 1000)
        return 9;
    // The first successful requests straddle the fake uint32 counter wrap.
    if (work.rpc_samples()[0].cycles != 7 || work.rpc_samples()[1].cycles != 21)
        return 8;
    for (const auto& sample : work.rpc_samples())
        if (!sample.cycles || sample.cycles > 1000)
            return 6;
    for (unsigned i = 0; i < 128; ++i)
        if (work.fanout_samples()[i].delivered != (i % 2 ? 1U : 2U) ||
            work.fanout_samples()[i].rejected != (i % 2 ? 1U : 0U))
            return 7;
    mixed_workload regression({});
    if (!regression.step(role::client, 50) || regression.step(role::server, 49) ||
        !regression.snapshot().fault_line)
        return 4;
    std::puts("H743 workload host functional accounting passed:1000 rounds,4000 handlers,1000 "
              "retained response retries");
}

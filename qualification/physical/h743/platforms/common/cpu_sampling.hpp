// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
extern "C"
{
    extern volatile std::uint32_t h743_cpu_tick_samples;
    extern volatile std::uint32_t h743_cpu_idle_tick_samples;
    void h743_cpu_sample_counts(std::uint32_t*, std::uint32_t*);
}
inline void h743_record_cpu_sample(bool idle)
{
    h743_cpu_tick_samples = h743_cpu_tick_samples + 1;
    if (idle)
        h743_cpu_idle_tick_samples = h743_cpu_idle_tick_samples + 1;
}

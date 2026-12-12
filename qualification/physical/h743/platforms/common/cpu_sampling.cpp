// SPDX-License-Identifier: MIT
#include "cpu_sampling.hpp"
#ifdef H743_ZEPHYR
#define OBSERVATION_SECTION ".dtcm_bss"
#else
#define OBSERVATION_SECTION ".dtcm"
#endif
extern "C"
{
    __attribute__((section(OBSERVATION_SECTION))) volatile std::uint32_t h743_cpu_tick_samples;
    __attribute__((section(OBSERVATION_SECTION))) volatile std::uint32_t h743_cpu_idle_tick_samples;
    void h743_cpu_sample_counts(std::uint32_t* total, std::uint32_t* idle)
    {
        std::uint32_t mask;
        asm volatile("mrs %0,primask; cpsid i" : "=r"(mask)::"memory");
        *total = h743_cpu_tick_samples;
        *idle = h743_cpu_idle_tick_samples;
        asm volatile("msr primask,%0" ::"r"(mask) : "memory");
    }
}

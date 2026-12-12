#ifdef AETHER_H743_CPU_PROFILE
#include "../profiling/profile.h"
#endif
#include "../common/cpu_sampling.hpp"
// SPDX-License-Identifier: MIT
#include <cstdint>
extern "C" void aether_h743_baremetal();
namespace
{
volatile std::uint32_t ticks = 0;
volatile std::uint32_t pending[2]{};
volatile bool in_wait = false;
} // namespace
extern "C" void SysTick_Handler()
{
    h743_record_cpu_sample(in_wait);
    ticks = ticks + 1;
    pending[0] = 1;
}
extern "C" std::uint64_t h743_ticks()
{
    return ticks;
}
extern "C" std::uint32_t _stack_bottom, _estack;
extern "C" std::uint32_t h743_stack_unused(unsigned role)
{
    if (role)
        return 0;
    const auto first = reinterpret_cast<std::uintptr_t>(&_stack_bottom);
    const auto end = reinterpret_cast<std::uintptr_t>(&_estack);
    auto address = first;
    while (address < end &&
           *reinterpret_cast<const volatile std::uint32_t*>(address) == 0xA5A5A5A5U)
        address += 4;
    return static_cast<std::uint32_t>(address - first);
}
extern "C" std::uint32_t h743_stack_capacity(unsigned role)
{
    return role ? 0 : 16384;
}
extern "C" std::uint32_t h743_irq_events()
{
    return ticks;
}
extern "C" std::uint32_t h743_timer_events()
{
    return ticks;
}
extern "C" void h743_lock() {}
extern "C" void h743_unlock() {}
extern "C" void h743_notify(unsigned role)
{
    if (role < 2)
        pending[role] = 1;
}
extern "C" void h743_wait(unsigned role, std::uint32_t delay)
{
    const auto start = ticks;
    in_wait = true;
    while (role < 2 && !pending[role] && static_cast<std::uint32_t>(ticks - start) < delay)
    {
#ifdef AETHER_H743_CPU_PROFILE
        h743_profile_wait_enter();
#endif
        asm volatile("wfi");
#ifdef AETHER_H743_CPU_PROFILE
        h743_profile_wait_exit();
#endif
    }
    in_wait = false;
    if (role < 2)
        pending[role] = 0;
}
int main()
{
#ifdef AETHER_H743_CPU_PROFILE
    h743_profile_clock_init();
#endif
    *reinterpret_cast<volatile std::uint32_t*>(0xE000E014) = 64000 - 1;
    *reinterpret_cast<volatile std::uint32_t*>(0xE000E018) = 0;
    *reinterpret_cast<volatile std::uint32_t*>(0xE000E010) = 7;
    aether_h743_baremetal();
}

namespace
{
volatile std::uint8_t benchmark_slot[32];
volatile bool benchmark_full = false;
} // namespace
extern "C" int h743_native_queue_roundtrip(const std::uint8_t* input, std::uint8_t* output)
{
    if (benchmark_full)
        return -1;
    for (unsigned i = 0; i < 32; ++i)
        benchmark_slot[i] = input[i];
    benchmark_full = true;
    for (unsigned i = 0; i < 32; ++i)
        output[i] = benchmark_slot[i];
    benchmark_full = false;
    return 0;
}
extern "C" int h743_native_notify_roundtrip()
{
    volatile unsigned value = 0;
    value = 1;
    const auto observed = value;
    value = 0;
    return observed == 1 ? 0 : -1;
}

extern "C" std::uint32_t h743_isr_notifications()
{
    return ticks;
}

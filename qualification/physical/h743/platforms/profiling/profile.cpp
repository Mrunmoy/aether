// SPDX-License-Identifier: MIT
#include "profile.h"

#include "format.hpp"
#include "platform.h"
#if defined(H743_PROFILE_FREERTOS)
#include <FreeRTOS.h>

#include <task.h>
#elif defined(H743_PROFILE_THREADX)
#include <tx_api.h>
extern "C"
{
#include <tx_execution_profile.h>
}
#elif defined(H743_ZEPHYR)
#include <zephyr/sys/cpu_load.h>
#endif
namespace
{
volatile uint32_t& reg(uintptr_t address)
{
    return *reinterpret_cast<volatile uint32_t*>(address);
}
struct clock_state
{
    uint32_t cr, cfgr, d1, d2, cr1, smcr, arr, psc, dier, sleep, enabled, scr;
    void read()
    {
        cr = reg(0x58024400);
        cfgr = reg(0x58024410);
        d1 = reg(0x58024418);
        d2 = reg(0x5802441C);
        cr1 = reg(0x40000000);
        smcr = reg(0x40000008);
        arr = reg(0x4000002C);
        psc = reg(0x40000028);
        dier = reg(0x4000000C);
        sleep = reg(0x58024510) & 1U;
        enabled = reg(0x580244E8) & 1U;
        scr = reg(0xE000ED10);
    }
    bool valid() const
    {
        // HSI enabled/ready, divider1; requested and active SYSCLK=HSI.
        // D1CPRE/HPRE/APB1 encoding0 selects divide1, TIMPRE=0.
        return (cr & 0x1DU) == 5U && (cfgr & 0x803FU) == 0 && (d1 & 0xF0FU) == 0 &&
               (d2 & 0x70U) == 0 && (cr1 & 0x379U) == 1U && smcr == 0 && arr == 0xFFFFFFFFU &&
               psc == 63 && dier == 0 && sleep == 1 && enabled == 1 && !(scr & 4U);
    }
    void print(h743_profile::line& output) const
    {
        output.number("rcc_cr", cr);
        output.number("rcc_cfgr", cfgr);
        output.number("rcc_d1cfgr", d1);
        output.number("rcc_d2cfgr", d2);
        output.number("timer_cr1", cr1);
        output.number("timer_smcr", smcr);
        output.number("timer_arr", arr);
        output.number("timer_psc", psc);
        output.number("timer_dier", dier);
        output.number("sleep_clock", sleep);
        output.number("timer_enabled", enabled);
        output.number("scb_scr", scr);
    }
};
clock_state initial_clock, final_clock;
uint32_t start_us, start_tick, idle_start, isr_start;
uint32_t elapsed, ticks, idle, isr;
int load;
uint32_t read_min = 0xFFFFFFFFU, read_max = 0;
const char* method;
volatile uint32_t wait_us, wait_start;
uint32_t irq_lock()
{
    uint32_t p;
    asm volatile("mrs %0, primask\ncpsid i" : "=r"(p)::"memory");
    return p;
}
void irq_unlock(uint32_t p)
{
    asm volatile("msr primask, %0" ::"r"(p) : "memory");
}
void counters(uint32_t& idle, uint32_t& isr)
{
    isr = 0;
#if defined(H743_PROFILE_FREERTOS)
    idle = ulTaskGetIdleRunTimeCounter();
#elif defined(H743_PROFILE_THREADX)
    EXECUTION_TIME i = 0, s = 0;
    if (_tx_execution_idle_time_get(&i) != TX_SUCCESS ||
        _tx_execution_isr_time_get(&s) != TX_SUCCESS)
        h743_finish(281);
    idle = static_cast<uint32_t>(i);
    isr = static_cast<uint32_t>(s);
#else
    idle = wait_us;
#endif
}
} // namespace
extern "C" void h743_profile_clock_init()
{
#if !defined(H743_ZEPHYR)
    // HSI64, APB1 prescaler=1: TIM2 kernel clock 64 MHz. No IRQ or DMA.
    reg(0x580244E8) = reg(0x580244E8) | 1U; // RCC_APB1LENR TIM2EN
    reg(0x58024510) = reg(0x58024510) | 1U; // RCC_APB1LLPENR TIM2LPEN
    const uint32_t clock_enabled = reg(0x580244E8);
    (void)clock_enabled;
    reg(0x40000000) = 0;
    reg(0x4000000C) = 0;
    reg(0x40000028) = 63;
    reg(0x4000002C) = 0xFFFFFFFFU;
    reg(0x40000014) = 1;
    reg(0x40000010) = 0;
    reg(0x40000024) = 0;
    reg(0x40000000) = 1;
#endif
}
extern "C" uint32_t h743_profile_clock()
{
    return reg(0x40000024);
}
extern "C" void h743_profile_wait_enter()
{
    wait_start = h743_profile_clock();
}
extern "C" void h743_profile_wait_exit()
{
    wait_us = wait_us + (h743_profile_clock() - wait_start);
}
extern "C" void h743_profile_start()
{
    // Retain TIM2 clock through ordinary sleep on every platform.
    reg(0x58024510) = reg(0x58024510) | 1U;
    initial_clock.read();
    if (!initial_clock.valid())
        h743_finish(282);
    const auto p = irq_lock();
    for (unsigned i = 0; i < 32; ++i)
    {
        const auto before = h743_profile_clock();
        const auto delta = h743_profile_clock() - before;
        if (delta < read_min)
            read_min = delta;
        if (delta > read_max)
            read_max = delta;
    }
#if defined(H743_ZEPHYR)
    if (cpu_load_get(true) < 0)
        h743_finish(283);
#endif
    counters(idle_start, isr_start);
    start_tick = static_cast<uint32_t>(h743_ticks());
    start_us = h743_profile_clock();
    irq_unlock(p);
}
extern "C" void h743_profile_stop()
{
    const auto p = irq_lock();
    elapsed = h743_profile_clock() - start_us;
    final_clock.read();
    ticks = static_cast<uint32_t>(h743_ticks()) - start_tick;
    counters(idle, isr);
    idle -= idle_start;
    isr -= isr_start;
#if defined(H743_ZEPHYR)
    load = cpu_load_get(false);
    method = "zephyr_native_idle_hook_permille";
#else
    load = -1;
#if defined(H743_PROFILE_FREERTOS)
    method = "freertos_idle_task_residency_isr_charged_to_task";
#elif defined(H743_PROFILE_THREADX)
    method = "threadx_native_idle_and_isr";
#else
    method = "baremetal_wfi_bracket_includes_wake_isr";
#endif
#endif
    irq_unlock(p);
}
extern "C" void h743_profile_report()
{
    const auto tick_us = static_cast<uint64_t>(ticks) * 1000000U / h743_tick_hz();
    const auto drift = elapsed > tick_us ? elapsed - tick_us : tick_us - elapsed;
    const bool native_valid =
#if defined(H743_ZEPHYR)
        load >= 0 && load <= 1000;
#else
        load == -1;
#endif
    const bool valid = initial_clock.valid() && final_clock.valid() && native_valid &&
                       elapsed > 0 && elapsed <= 60000000U && drift <= 3000 && idle <= elapsed &&
                       isr <= elapsed - idle && load <= 1000;
#if defined(H743_ZEPHYR)
    constexpr unsigned idle_available = 0, isr_available = 0;
    const auto nonidle_ppm = load >= 0 ? static_cast<uint64_t>(load) * 1000U : 0;
#else
    constexpr unsigned idle_available = 1;
#if defined(H743_PROFILE_THREADX)
    constexpr unsigned isr_available = 1;
#else
    constexpr unsigned isr_available = 0;
#endif
    const auto nonidle_ppm =
        elapsed && idle <= elapsed ? static_cast<uint64_t>(elapsed - idle) * 1000000U / elapsed : 0;
#endif
    h743_profile::line output;
    output.text("H743_CPU_PROFILE method=");
    output.text(method);
    output.number("elapsed_us", elapsed);
    output.number("ticks", ticks);
    output.number("idle_us", idle);
    output.number("isr_us", isr);
    output.native_load(load);
    output.number("valid", valid ? 1 : 0);
    final_clock.print(output);
    output.number("idle_us_available", idle_available);
    output.number("isr_us_available", isr_available);
    output.number("nonidle_ppm", nonidle_ppm);
    output.number("read_pairs", 32);
    output.number("read_min_us", read_min);
    output.number("read_max_us", read_max);
    output.character('\n');
    if (!output.good)
        h743_finish(285);
    h743_write(output.bytes);
    if (!valid)
        h743_finish(284);
}

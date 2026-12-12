#include "../common/cpu_sampling.hpp"
// SPDX-License-Identifier: MIT
#include "platform.h"

#include <cstdint>
#include <zephyr/linker/section_tags.h>
extern "C"
{
    __dtcm_bss_section volatile std::uint32_t h743_terminal_status;
    __dtcm_bss_section volatile std::uint32_t h743_log_total;
    __dtcm_bss_section volatile char h743_log_buffer[65536];
}
#include <cmsis_core.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
K_MUTEX_DEFINE(workload_mutex);
K_MSGQ_DEFINE(benchmark_queue, 32, 1, 4);
K_SEM_DEFINE(benchmark_signal, 0, 1);
K_SEM_DEFINE(ready0, 0, 1);
K_SEM_DEFINE(ready1, 0, 1);
K_THREAD_STACK_DEFINE(producer_stack, 8192);
K_THREAD_STACK_DEFINE(consumer_stack, 8192);
namespace
{
k_thread tasks[2];
k_sem* ready[2]{&ready0, &ready1};
volatile std::uint32_t timer_events = 0, irq_events = 0;
const device* console = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
void producer(void*, void*, void*)
{
    aether_h743_producer();
    h743_finish(240);
}
void consumer(void*, void*, void*)
{
    aether_h743_consumer();
    // Zephyr completes this task normally; producer owns terminal reporting.
}
void tick(k_timer*)
{
    timer_events = timer_events + 1;
    k_sem_give(&ready0);
}
} // namespace
K_TIMER_DEFINE(wake_timer, tick, nullptr);
extern "C" void sys_trace_isr_enter_user()
{
    irq_events = irq_events + 1;
    if (__get_IPSR() == 15)
    {
        const char* name = k_thread_name_get(k_current_get());
        const bool idle = name && name[0] == 'i' && name[1] == 'd' && name[2] == 'l' &&
                          name[3] == 'e' && name[4] == '\0';
        h743_record_cpu_sample(idle);
    }
}
extern "C" void h743_lock()
{
    if (k_mutex_lock(&workload_mutex, K_FOREVER) != 0)
        h743_finish(242);
}
extern "C" void h743_unlock()
{
    if (k_mutex_unlock(&workload_mutex) != 0)
        h743_finish(243);
}
extern "C" void h743_notify(unsigned role)
{
    if (role > 1)
        h743_finish(244);
    k_sem_give(ready[role]);
}
extern "C" void h743_wait(unsigned role, std::uint32_t ticks)
{
    if (role > 1)
        h743_finish(245);
    const int status = k_sem_take(ready[role], K_TICKS(ticks));
    if (status != 0 && status != -EAGAIN && status != -EBUSY)
        h743_finish(246);
}
extern "C" std::uint64_t h743_ticks()
{
    return static_cast<std::uint64_t>(k_uptime_ticks());
}
extern "C" std::uint32_t h743_tick_hz()
{
    return CONFIG_SYS_CLOCK_TICKS_PER_SEC;
}
extern "C" std::uint32_t h743_cpu_hz()
{
    return CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC;
}
extern "C" std::uint32_t h743_cycles()
{
    return DWT->CYCCNT;
}
extern "C" std::uint32_t h743_timer_events()
{
    return timer_events;
}
extern "C" std::uint32_t h743_irq_events()
{
    return irq_events;
}
extern "C" std::uint32_t h743_cache_state()
{
    return (SCB->CCR >> 16) & 3U;
}
extern "C" std::uint32_t h743_stack_capacity(unsigned role)
{
    return role < 2 ? 8192 : 0;
}
extern "C" std::uint32_t h743_stack_unused(unsigned role)
{
    size_t bytes = 0;
    if (role > 1 || k_thread_stack_space_get(&tasks[role], &bytes) != 0)
        return 0;
    return static_cast<std::uint32_t>(bytes);
}
extern "C" void h743_write(const char* text)
{
    while (*text)
    {
        h743_log_buffer[h743_log_total % 65536] = *text;
        h743_log_total = h743_log_total + 1;
        auto* flags = reinterpret_cast<volatile std::uint32_t*>(0x4001101c);
        std::uint32_t attempts = 64000000;
        while (!(*flags & (1U << 7)) && --attempts)
        {
        }
        if (!attempts)
        {
            h743_terminal_status = 0xee;
            __DSB();
            irq_lock();
            for (;;)
                asm volatile("wfi");
        }
        *reinterpret_cast<volatile std::uint32_t*>(0x40011028) =
            static_cast<unsigned char>(*text++);
    }
}
extern "C" int h743_uart_try_read(std::uint8_t* byte)
{
    if (!byte)
        return -1;
    return uart_poll_in(console, byte) == 0 ? 1 : 0;
}
extern "C" int h743_uart_try_write(std::uint8_t byte)
{
    auto* flags = reinterpret_cast<volatile std::uint32_t*>(0x4001101c);
    if (!(*flags & (1U << 7)))
        return 0;
    *reinterpret_cast<volatile std::uint32_t*>(0x40011028) = byte;
    return 1;
}
extern "C" void h743_finish(int status)
{
    h743_write(status ? "AETHER H743 TERMINAL FAIL\r\n" : "AETHER H743 TERMINAL PASS\r\n");
    auto* flags = reinterpret_cast<volatile std::uint32_t*>(0x4001101c);
    std::uint32_t attempts = 64000000;
    while (!(*flags & (1U << 6)) && --attempts)
    {
    }
    if (!attempts)
    {
        h743_terminal_status = 0xed;
        __DSB();
        irq_lock();
        for (;;)
            asm volatile("wfi");
    }
    h743_terminal_status = status ? static_cast<std::uint32_t>(status) : 0x600d;
    __DSB();
    irq_lock();
    for (;;)
        asm volatile("wfi");
}
int main()
{
    if (!device_is_ready(console))
        return 1;
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    k_thread_create(&tasks[0], producer_stack, K_THREAD_STACK_SIZEOF(producer_stack), producer,
                    nullptr, nullptr, nullptr, 5, 0, K_FOREVER);
    k_thread_create(&tasks[1], consumer_stack, K_THREAD_STACK_SIZEOF(consumer_stack), consumer,
                    nullptr, nullptr, nullptr, 5, 0, K_FOREVER);
    k_timer_start(&wake_timer, K_MSEC(10), K_MSEC(10));
    k_thread_start(&tasks[0]);
    k_thread_start(&tasks[1]);
    return 0;
}

extern "C" int h743_native_queue_roundtrip(const std::uint8_t* input, std::uint8_t* output)
{
    return (k_msgq_put(&benchmark_queue, input, K_NO_WAIT) == 0 &&
            k_msgq_get(&benchmark_queue, output, K_NO_WAIT) == 0)
               ? 0
               : -1;
}
extern "C" int h743_native_notify_roundtrip()
{
    k_sem_give(&benchmark_signal);
    return (k_sem_take(&benchmark_signal, K_NO_WAIT) == 0) ? 0 : -1;
}

extern "C" std::uint32_t h743_isr_notifications()
{
    return timer_events;
}

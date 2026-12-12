#ifdef AETHER_H743_CPU_PROFILE
#include "../profiling/profile.h"
#endif
#include "../common/cpu_sampling.hpp"
// SPDX-License-Identifier: MIT
#include "platform.h"

#include <cstdint>
#include <tx_api.h>
namespace
{
TX_THREAD tasks[2];
alignas(8) ULONG stacks[2][2048];
TX_QUEUE benchmark_queue;
ULONG benchmark_bytes[8];
TX_SEMAPHORE benchmark_signal;
TX_MUTEX mutex;
TX_SEMAPHORE ready[2];
TX_TIMER timer;
volatile std::uint32_t timer_events = 0, isr_notifications = 0;
void producer(ULONG)
{
    aether_h743_producer();
    h743_finish(220);
}
void consumer(ULONG)
{
    aether_h743_consumer();
    // Returning completes the native ThreadX task; producer owns terminal reporting.
}
void tick(ULONG)
{
    timer_events = timer_events + 1;
    h743_notify(0);
}
} // namespace
extern "C" volatile std::uint32_t h743_native_irq_events;
extern "C" void h743_lock()
{
    if (tx_mutex_get(&mutex, TX_WAIT_FOREVER) != TX_SUCCESS)
        h743_finish(222);
}
extern "C" void h743_unlock()
{
    if (tx_mutex_put(&mutex) != TX_SUCCESS)
        h743_finish(223);
}
extern "C" void h743_notify(unsigned role)
{
    if (role > 1)
        h743_finish(224);
    const auto status = tx_semaphore_ceiling_put(&ready[role], 1);
    if (status != TX_SUCCESS && status != TX_CEILING_EXCEEDED)
        h743_finish(224);
}
extern "C" void h743_wait(unsigned role, std::uint32_t ticks)
{
    if (role > 1 || tx_thread_identify() != &tasks[role])
        h743_finish(225);
    const auto status = tx_semaphore_get(&ready[role], ticks);
    if (status != TX_SUCCESS && status != TX_NO_INSTANCE)
        h743_finish(226);
}
extern "C" std::uint64_t h743_ticks()
{
    return tx_time_get();
}
extern "C" std::uint32_t h743_timer_events()
{
    return timer_events;
}
extern "C" std::uint32_t h743_irq_events()
{
    return h743_native_irq_events;
}
extern "C" std::uint32_t h743_stack_unused(unsigned role)
{
    if (role > 1)
        return 0;
    std::uint32_t words = 0;
    while (words < 2048 && stacks[role][words] == 0xefefefefUL)
        ++words;
    return words * sizeof(ULONG);
}
extern "C" std::uint32_t h743_stack_capacity(unsigned role)
{
    return role < 2 ? sizeof(stacks[role]) : 0;
}
extern "C" void tx_application_define(void*)
{
    if (tx_queue_create(&benchmark_queue, const_cast<char*>("bench"), 8, benchmark_bytes,
                        sizeof(benchmark_bytes)) != TX_SUCCESS ||
        tx_semaphore_create(&benchmark_signal, const_cast<char*>("bench"), 0) != TX_SUCCESS)
        h743_finish(231);
    if (tx_mutex_create(&mutex, const_cast<char*>("lock"), TX_INHERIT) != TX_SUCCESS)
        h743_finish(227);
    for (unsigned i = 0; i < 2; ++i)
        if (tx_semaphore_create(&ready[i], const_cast<char*>("ready"), 0) != TX_SUCCESS)
            h743_finish(228);
    if (tx_thread_create(&tasks[0], const_cast<char*>("producer"), producer, 0, stacks[0],
                         sizeof(stacks[0]), 4, 4, 1, TX_AUTO_START) != TX_SUCCESS ||
        tx_thread_create(&tasks[1], const_cast<char*>("consumer"), consumer, 0, stacks[1],
                         sizeof(stacks[1]), 4, 4, 1, TX_AUTO_START) != TX_SUCCESS ||
        tx_timer_create(&timer, const_cast<char*>("wake"), tick, 0, 10, 10, TX_AUTO_ACTIVATE) !=
            TX_SUCCESS)
        h743_finish(229);
}
int main()
{
#ifdef AETHER_H743_CPU_PROFILE
    h743_profile_clock_init();
#endif
    tx_kernel_enter();
    h743_finish(230);
}

extern "C" int h743_native_queue_roundtrip(const std::uint8_t* input, std::uint8_t* output)
{
    return (tx_queue_send(&benchmark_queue, const_cast<std::uint8_t*>(input), TX_NO_WAIT) ==
                TX_SUCCESS &&
            tx_queue_receive(&benchmark_queue, output, TX_NO_WAIT) == TX_SUCCESS)
               ? 0
               : -1;
}
extern "C" int h743_native_notify_roundtrip()
{
    return (tx_semaphore_put(&benchmark_signal) == TX_SUCCESS &&
            tx_semaphore_get(&benchmark_signal, TX_NO_WAIT) == TX_SUCCESS)
               ? 0
               : -1;
}

extern "C" void h743_tick_isr()
{
    if ((h743_native_irq_events % 10) == 0)
    {
        const auto status = tx_semaphore_ceiling_put(&ready[1], 1);
        if (status != TX_SUCCESS && status != TX_CEILING_EXCEEDED)
            h743_finish(232);
        isr_notifications = isr_notifications + 1;
    }
}
extern "C" std::uint32_t h743_isr_notifications()
{
    return isr_notifications;
}

extern "C" void h743_tick_sample()
{
    h743_record_cpu_sample(tx_thread_identify() == nullptr);
}

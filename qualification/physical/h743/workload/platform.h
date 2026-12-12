/* SPDX-License-Identifier: MIT */
#ifndef AETHER_H743_PLATFORM_H
#define AETHER_H743_PLATFORM_H
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif
    void h743_lock(void);
    void h743_unlock(void);
    void h743_wait(unsigned role, uint32_t ticks);
    void h743_notify(unsigned role);
    uint64_t h743_ticks(void);
    uint32_t h743_cycles(void);
    uint32_t h743_tick_hz(void);
    uint32_t h743_cpu_hz(void);
    uint32_t h743_timer_events(void);
    uint32_t h743_cache_state(void);
    uint32_t h743_irq_events(void);
    uint32_t h743_isr_notifications(void);
    void h743_cpu_sample_counts(uint32_t* total, uint32_t* idle);
    uint32_t h743_stack_unused(unsigned role);
    uint32_t h743_stack_capacity(unsigned role);
    /* Dedicated measurement objects; zero means success. */
    int h743_native_queue_roundtrip(const uint8_t input[32], uint8_t output[32]);
    int h743_native_notify_roundtrip(void);
    void h743_write(const char* text);
    void h743_finish(int status);
    void aether_h743_baremetal(void);
    void aether_h743_producer(void);
    void aether_h743_consumer(void);
#ifdef __cplusplus
}
#endif
#endif

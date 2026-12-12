// SPDX-License-Identifier: MIT
// Deterministic host hooks validate control flow/formatting, never physical timing.
#include "platform.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" void combined_irq_notify();
namespace
{
uint64_t ticks{};
uint32_t cycles{};
bool locked{};
int status = -1;
} // namespace
extern "C" void h743_lock()
{
    if (locked)
        std::abort();
    locked = true;
}
extern "C" void h743_unlock()
{
    if (!locked)
        std::abort();
    locked = false;
}
extern "C" void h743_wait(unsigned, uint32_t amount)
{
    if (locked)
        std::abort();
    ticks += amount;
    combined_irq_notify();
}
extern "C" void h743_notify(unsigned) {}
extern "C" uint64_t h743_ticks()
{
    return ticks;
}
extern "C" uint32_t h743_cycles()
{
    cycles += 10;
    return cycles;
}
extern "C" uint32_t h743_tick_hz()
{
    return 1000;
}
extern "C" uint32_t h743_cpu_hz()
{
    return 64000000;
}
extern "C" uint32_t h743_timer_events()
{
    return static_cast<uint32_t>(ticks / 10);
}
extern "C" uint32_t h743_cache_state()
{
    return 0;
}
extern "C" uint32_t h743_irq_events()
{
    return static_cast<uint32_t>(ticks);
}
extern "C" uint32_t h743_isr_notifications()
{
    return static_cast<uint32_t>(ticks / 10);
}
extern "C" void h743_cpu_sample_counts(uint32_t* total, uint32_t* idle)
{
    *total = static_cast<uint32_t>(ticks);
    *idle = static_cast<uint32_t>(ticks / 2);
}
extern "C" uint32_t h743_stack_unused(unsigned)
{
    return 0;
}
extern "C" uint32_t h743_stack_capacity(unsigned)
{
    return 0;
}
extern "C" int h743_native_queue_roundtrip(const uint8_t input[32], uint8_t output[32])
{
    std::memcpy(output, input, 32);
    return 0;
}
extern "C" int h743_native_notify_roundtrip()
{
    return 0;
}
extern "C" void h743_write(const char* text)
{
    // Startup recovery diagnostics occur under the fixture platform lock.
    std::fputs(text, stdout);
}
extern "C" void h743_finish(int result)
{
    status = result;
    std::puts(result == 0 ? "AETHER H743 TERMINAL PASS" : "AETHER H743 TERMINAL FAIL");
}
int main()
{
    aether_h743_baremetal();
    return status == 0 ? 0 : 1;
}

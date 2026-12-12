// SPDX-License-Identifier: MIT
// Board mapping follows Hephaestus eb587d365a2453753587c3d1432fad3e67f87cab,
// hw_tests/startup/stm32h743iit6 and examples/boards/stm32h743 (MIT, Mrunmoy 2026).
#include <cstdint>
#ifdef H743_ENABLE_CACHE
#define __ICACHE_PRESENT 1U
#define __DCACHE_PRESENT 1U
#define __FPU_PRESENT 1U
#define __MPU_PRESENT 1U
#define __NVIC_PRIO_BITS 4U
typedef enum
{
    NonMaskableInt_IRQn = -14,
    HardFault_IRQn = -13,
    MemoryManagement_IRQn = -12,
    BusFault_IRQn = -11,
    UsageFault_IRQn = -10,
    SVCall_IRQn = -5,
    DebugMonitor_IRQn = -4,
    PendSV_IRQn = -2,
    SysTick_IRQn = -1
} IRQn_Type;
#include <core_cm7.h>
#endif
namespace
{
volatile std::uint32_t& reg(std::uintptr_t address)
{
    return *reinterpret_cast<volatile std::uint32_t*>(address);
}
} // namespace
extern "C"
{
    __attribute__((section(".dtcm"))) volatile std::uint32_t h743_terminal_status;
    __attribute__((section(".dtcm"))) volatile std::uint32_t h743_log_total;
    __attribute__((section(".dtcm"))) volatile char h743_log_buffer[65536];
    void board_init()
    {
        reg(0xE000ED88) = reg(0xE000ED88) | (0x00f00000); // FPU access; all images use softfp ABI.
        asm volatile("dsb; isb" ::: "memory");
        reg(0xE000ED08) = 0x08000000;
        // HSI reset clock. No external crystal/PLL or cache assumptions.
        reg(0x58024400) = reg(0x58024400) | (1);
        while ((reg(0x58024400) & 4) == 0)
        {
        }
        reg(0x58024410) = reg(0x58024410) & (~7U);
        while ((reg(0x58024410) & (7U << 3)) != 0)
        {
        }
        reg(0x58024418) = 0;
        reg(0x5802441c) = 0;
        reg(0x58024420) = 0;
        reg(0x580244e0) = reg(0x580244e0) | (1);
        const auto ahb_sync = reg(0x580244e0);
        (void)ahb_sync;
        reg(0x58020000) = (reg(0x58020000) & ~((3U << 18) | (3U << 20))) | (2U << 18) | (2U << 20);
        reg(0x58020024) = (reg(0x58020024) & ~((15U << 4) | (15U << 8))) | (7U << 4) | (7U << 8);
        reg(0x5802000c) = (reg(0x5802000c) & ~(3U << 20)) | (1U << 20);
        reg(0x58024454) = reg(0x58024454) & (~(7U << 3));
        reg(0x580244f0) = reg(0x580244f0) | (1U << 4);
        const auto apb_sync = reg(0x580244f0);
        (void)apb_sync;
        reg(0x40011000) = 0;
        reg(0x4001100c) = 556;
        reg(0x40011000) = 1U | 4U | 8U;
        reg(0xE000EDFC) = reg(0xE000EDFC) | (1U << 24);
        reg(0xE0001FB0) = 0xC5ACCE55;
#ifdef H743_ENABLE_CACHE
        SCB_EnableICache();
        SCB_EnableDCache();
#endif
        reg(0xE0001004) = 0;
        reg(0xE0001000) = reg(0xE0001000) | (1);
    }
    std::uint32_t h743_cache_state()
    {
        return (reg(0xE000ED14) >> 16) & 3U;
    }
    int h743_uart_try_read(std::uint8_t* output)
    {
        if (!output)
            return -1;
        const auto flags = reg(0x4001101c);
        if (flags & 15U)
        {
            reg(0x40011020) = flags & 15U;
            return -1;
        }
        if (!(flags & (1U << 5)))
            return 0;
        *output = static_cast<std::uint8_t>(reg(0x40011024));
        return 1;
    }
    int h743_uart_try_write(std::uint8_t byte)
    {
        if (!(reg(0x4001101c) & (1U << 7)))
            return 0;
        reg(0x40011028) = byte;
        return 1;
    }
    void h743_write(const char* text)
    {
        while (*text)
        {
            h743_log_buffer[h743_log_total % 65536] = *text;
            h743_log_total = h743_log_total + 1;
            std::uint32_t attempts = 64000000;
            while ((reg(0x4001101c) & (1U << 7)) == 0 && --attempts)
            {
            }
            if (!attempts)
            {
                h743_terminal_status = 0xee;
                asm volatile("cpsid i");
                for (;;)
                    asm volatile("wfi");
            }
            reg(0x40011028) = static_cast<std::uint8_t>(*text++);
        }
    }
    std::uint32_t h743_tick_hz()
    {
        return 1000;
    }
    std::uint32_t h743_cpu_hz()
    {
        return 64000000;
    }
    std::uint32_t h743_cycles()
    {
        return reg(0xE0001004);
    }
    void h743_finish(int result)
    {
        h743_write(result == 0 ? "AETHER H743 TERMINAL PASS\r\n" : "AETHER H743 TERMINAL FAIL\r\n");
        std::uint32_t drain_attempts = 64000000;
        while ((reg(0x4001101c) & (1U << 6)) == 0 && --drain_attempts)
        {
        }
        if (!drain_attempts)
        {
            h743_terminal_status = 0xed;
            asm volatile("dsb; cpsid i" ::: "memory");
            for (;;)
                asm volatile("wfi");
        }
        asm volatile("dsb" ::: "memory");
        h743_terminal_status = result == 0 ? 0x600d : static_cast<std::uint32_t>(result);
        asm volatile("dsb; cpsid i" ::: "memory");
        for (;;)
            asm volatile("wfi");
    }
    __attribute__((section(".dtcm"))) volatile std::uint32_t h743_fault_snapshot[16];
    void h743_fault_entry(const std::uint32_t* frame, std::uint32_t exception_return)
    {
        std::uint32_t ipsr;
        asm volatile("mrs %0,ipsr" : "=r"(ipsr));
        h743_fault_snapshot[0] = 0xfa017001;
        h743_fault_snapshot[1] = ipsr;
        h743_fault_snapshot[2] = reg(0xE000ED28);
        h743_fault_snapshot[3] = reg(0xE000ED2C);
        h743_fault_snapshot[4] = reg(0xE000ED34);
        h743_fault_snapshot[5] = reg(0xE000ED38);
        h743_fault_snapshot[6] = exception_return;
        h743_fault_snapshot[7] = reinterpret_cast<std::uintptr_t>(frame);
        const auto address = reinterpret_cast<std::uintptr_t>(frame);
        if ((address >= 0x24000000 && address <= 0x24080000 - 32) ||
            (address >= 0x20000000 && address <= 0x20020000 - 32))
            for (unsigned i = 0; i < 8; ++i)
                h743_fault_snapshot[i + 8] = frame[i];
        h743_finish(0xef);
    }
    void Default_Handler()
    {
        h743_fault_entry(nullptr, 0);
    }
    void _init() {}
    void _fini() {}
}

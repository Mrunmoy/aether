/* SPDX-License-Identifier: MIT */
/* Startup/semihosting derived from protocol/examples/baremetal/firmware.c.
 * Cortex-M vector boot is executed only on QEMU microbit (Cortex-M0).
 * Cortex-A9 assembly entry is a compile/link probe, not board initialization. */
#include <stdint.h>
extern uint32_t __data_start__, __data_end__, __data_load__, __bss_start__, __bss_end__;
extern int sdk_check(void);
static void semihost(uint32_t operation, const void* argument)
{
    register uint32_t op __asm__("r0") = operation;
    register const void* arg __asm__("r1") = argument;
#if defined(__ARM_ARCH_7A__)
    __asm__ volatile("svc 0x123456" : "+r"(op) : "r"(arg) : "memory");
#else
    __asm__ volatile("bkpt 0xab" : "+r"(op) : "r"(arg) : "memory");
#endif
}
__attribute__((noreturn, used)) void boot_entry(void)
{
    uint32_t* destination;
    uint32_t* source = &__data_load__;
    uint32_t result;
    uint32_t exit_arguments[2];
    for (destination = &__data_start__; destination != &__data_end__; ++destination)
        *destination = *source++;
    for (destination = &__bss_start__; destination != &__bss_end__; ++destination)
        *destination = 0;
    result = (uint32_t)sdk_check();
    exit_arguments[0] = 0x20026u;
    exit_arguments[1] = result;
#ifdef AETHER_SDK_C_ONLY
    semihost(4, result == 0 ? "AETHER INSTALLED ARM C99 SDK PASS\n"
                            : "AETHER INSTALLED ARM C99 SDK FAIL\n");
#else
    semihost(4, result == 0 ? "AETHER INSTALLED ARM CPP SDK PASS\n"
                            : "AETHER INSTALLED ARM CPP SDK FAIL\n");
#endif
    semihost(0x20, exit_arguments);
    for (;;)
    {
    }
}
#if defined(__ARM_ARCH_7A__)
__asm__(".arm\n.global reset_handler\n.type reset_handler,%function\n"
        "reset_handler:\nldr sp, =0x20004000\nb boot_entry\n");
#else
__asm__(".thumb\n.global reset_handler\n.type reset_handler,%function\n.thumb_func\n"
        "reset_handler:\nb boot_entry\n"
        ".section .vectors,\"a\",%progbits\n.word 0x20004000\n.word reset_handler\n.previous\n");
#endif

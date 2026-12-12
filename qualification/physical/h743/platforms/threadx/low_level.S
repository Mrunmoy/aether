/* SPDX-License-Identifier: MIT
 * Adapted from Eclipse ThreadX 4b6e8100 ports/cortex_m7/gnu/example_build/
 * tx_initialize_low_level.S, Copyright Microsoft Corporation, MIT.
 */
.syntax unified
.cpu cortex-m7
.thumb
.section .text
.global _tx_initialize_low_level
.thumb_func
_tx_initialize_low_level:
 cpsid i
 ldr r0,=_tx_initialize_unused_memory
 ldr r1,=_ebss
 str r1,[r0]
 ldr r0,=_tx_thread_system_stack_ptr
 ldr r1,=_estack
 str r1,[r0]
 ldr r0,=0xE000E014
 ldr r1,=63999
 str r1,[r0]
 movs r1,#0
 str r1,[r0,#4]
 movs r1,#7
 str r1,[r0,#-4]
 ldr r0,=0xE000ED1C
 ldr r1,=0xFF000000
 str r1,[r0]
 ldr r1,=0x40FF0000
 str r1,[r0,#4]
 bx lr
.global SysTick_Handler
.thumb_func
SysTick_Handler:
 push {r0,lr}
 ldr r0,=h743_native_irq_events
 ldr r1,[r0]
 adds r1,#1
 str r1,[r0]
 bl h743_tick_sample
 bl _tx_timer_interrupt
 bl h743_tick_isr
 pop {r0,lr}
 bx lr
.section .bss
.align 2
.global h743_native_irq_events
h743_native_irq_events: .space 4

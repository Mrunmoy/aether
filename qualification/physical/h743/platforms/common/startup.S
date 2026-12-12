/* SPDX-License-Identifier: MIT
 * STM32H743IIT6 mapping follows Hephaestus eb587d3 startup (MIT, Mrunmoy 2026).
 * Minimal vector table: this fixture enables only core exception interrupts.
 */
.syntax unified
.cpu cortex-m7
.thumb
.section .isr_vector,"a",%progbits
.global g_vector_table
g_vector_table:
.word _estack,Reset_Handler,Default_Handler,Fault_Handler
.word Fault_Handler,Fault_Handler,Fault_Handler,0,0,0,0
.word SVC_Handler,Default_Handler,0,PendSV_Handler,SysTick_Handler
.rept 150
.word Default_Handler
.endr
.section .text.Reset_Handler,"ax",%progbits
.global Reset_Handler
.thumb_func
Reset_Handler:
 ldr r0,=_sdata
 ldr r1,=_edata
 ldr r2,=_sidata
1: cmp r0,r1
 bcs 2f
 ldr r3,[r2],#4
 str r3,[r0],#4
 b 1b
2: ldr r0,=_sbss
 ldr r1,=_ebss
 movs r2,#0
3: cmp r0,r1
 bcs 4f
 str r2,[r0],#4
 b 3b
4: ldr r0,=0xE000EF94
 ldr r1,[r0]
 orr r1,r1,#1
 str r1,[r0]
 dsb
 isb
 ldr r0,=_sdtcm
 ldr r1,=_edtcm
 movs r2,#0
7: cmp r0,r1
 bcs 8f
 str r2,[r0],#4
 b 7b
8: ldr r0,=_stack_bottom
 ldr r1,=_estack
 ldr r2,=0xA5A5A5A5
5: cmp r0,r1
 bcs 6f
 str r2,[r0],#4
 b 5b
6: bl board_init
 bl __libc_init_array
 bl main
 b Default_Handler

.section .text.Fault_Handler,"ax",%progbits
.global Fault_Handler
.thumb_func
Fault_Handler:
 tst lr,#4
 ite eq
 mrseq r0,msp
 mrsne r0,psp
 mov r1,lr
 b h743_fault_entry

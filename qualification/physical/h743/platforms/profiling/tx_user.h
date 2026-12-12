/* SPDX-License-Identifier: MIT */
#pragma once
#define TX_EXECUTION_PROFILE_ENABLE
#define TX_CORTEX_M_EPK
#define TX_EXECUTION_TIME_SOURCE (*(volatile unsigned long *)0x40000024UL)
#define TX_EXECUTION_MAX_TIME_SOURCE 0xFFFFFFFFUL

/* SPDX-License-Identifier: MIT */
#ifndef H743_UART_SERVICE_H
#define H743_UART_SERVICE_H
#include "echo_core.h"
typedef struct h743_uart_io
{
    void* context;
    int (*read)(void*, uint8_t*);
    int (*write)(void*, uint8_t);
} h743_uart_io;
typedef struct h743_uart_fixture
{
    aether_lite_context runtime;
    aether_lite_registration registrations[2];
    echo_handlers handlers;
    uint8_t rx[100], tx[100], scratch[64];
    uint32_t counters[9];
    uint32_t start_ms, last_rx_ms, now_ms, note_value;
    int rx_active, note_pending, finishing, failed;
} h743_uart_fixture;
/* All calls main/task-only, serialized. IO returns 1 accepted, 0 not ready, -1 error.
 * Each progress performs at most 16 one-byte IO calls. No threads/heap/driver state. */
int h743_uart_fixture_init(h743_uart_fixture*, uint32_t now_ms);
/* 0 progress/idle, 1 Finish response drained, -1 failure. */
int h743_uart_fixture_progress(h743_uart_fixture*, h743_uart_io, uint32_t now_ms);
#endif

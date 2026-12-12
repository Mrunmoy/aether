/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "service.h"

#include <fcntl.h>
#include <unistd.h>

#include <errno.h>
#include <stdio.h>
#include <time.h>
static uint32_t milliseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint32_t)((uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u);
}
static int read_byte(void* context, uint8_t* byte)
{
    ssize_t count;
    (void)context;
    count = read(STDIN_FILENO, byte, 1);
    if (count == 1)
        return 1;
    if (count < 0 && (errno == EAGAIN || errno == EINTR))
        return 0;
    return -1;
}
static int write_byte(void* context, uint8_t byte)
{
    static unsigned calls;
    ssize_t count;
    (void)context;
    /* Deterministic would-block coverage without consuming the offered byte. */
    if (++calls % 5u == 0u)
        return 0;
    count = write(STDOUT_FILENO, &byte, 1);
    if (count == 1)
        return 1;
    if (count < 0 && (errno == EAGAIN || errno == EINTR))
        return 0;
    return -1;
}
int main(void)
{
    h743_uart_fixture fixture;
    h743_uart_io io = {NULL, read_byte, write_byte};
    struct timespec pause = {0, 100000};
    if (fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK) == -1 ||
        fcntl(STDOUT_FILENO, F_SETFL, O_NONBLOCK) == -1 ||
        h743_uart_fixture_init(&fixture, milliseconds()) != 0)
        return 1;
    for (;;)
    {
        int result = h743_uart_fixture_progress(&fixture, io, milliseconds());
        if (result)
        {
            if (result == 1)
                fputs("AETHER H743 TERMINAL PASS\r\n", stdout);
            return result == 1 ? 0 : 2;
        }
        (void)nanosleep(&pause, NULL);
    }
}

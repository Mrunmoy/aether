/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com> */
#include "aether/stream.h"
#include "aether/wire.h"

#include <stddef.h>
#include <stdint.h>

extern uint32_t __data_start__;
extern uint32_t __data_end__;
extern uint32_t __data_load__;
extern uint32_t __bss_start__;
extern uint32_t __bss_end__;

static const uint8_t k_golden[] = {0x41, 0x54, 0x48, 0x52, 0x01, 0x03, 0x00, 0x00, 0x08, 0x07,
                                   0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x18, 0x17, 0x16, 0x15,
                                   0x14, 0x13, 0x12, 0x11, 0x24, 0x23, 0x22, 0x21, 0x03, 0x00,
                                   0x00, 0x00, 0xa1, 0xb2, 0xc3, 0xfb, 0xe4, 0x55, 0xdd};

static void semihost(uint32_t operation, const void* argument)
{
    register uint32_t operation_register __asm__("r0") = operation;
    register const void* argument_register __asm__("r1") = argument;
    __asm__ volatile("bkpt 0xab" : "+r"(operation_register) : "r"(argument_register) : "memory");
}

__attribute__((noreturn)) static void finish(uint32_t code)
{
    const uint32_t arguments[] = {0x20026u, code};
    semihost(4, code == 0 ? "AETHER C99 BAREMETAL PASS\n" : "AETHER C99 BAREMETAL FAIL\n");
    semihost(0x20, arguments);
    for (;;)
    {
    }
}

static void check(int condition, uint32_t line)
{
    if (!condition)
    {
        finish(line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

static int same(const uint8_t* first, const uint8_t* second, size_t size)
{
    size_t i;
    for (i = 0; i < size; ++i)
    {
        if (first[i] != second[i])
        {
            return 0;
        }
    }
    return 1;
}

static void run_checks(void)
{
    const uint8_t payload[] = {0xa1, 0xb2, 0xc3};
    const aether_wire_metadata metadata = {AETHER_WIRE_REQUEST, UINT64_C(0x0102030405060708),
                                           UINT64_C(0x1112131415161718), UINT32_C(0x21222324)};
    uint8_t encoded[sizeof(k_golden)];
    uint8_t short_output[sizeof(k_golden) - 1];
    uint8_t first_storage[64];
    uint8_t second_storage[64];
    uint8_t damaged[sizeof(k_golden)];
    aether_stream first;
    aether_stream second;
    aether_stream_result fed;
    aether_wire_encode_result written;
    aether_wire_decode_result decoded;
    size_t i;

    decoded = aether_wire_decode(k_golden, sizeof(k_golden), 3);
    CHECK(decoded.status == AETHER_WIRE_OK);
    CHECK(decoded.metadata.generation == metadata.generation);
    CHECK(decoded.metadata.correlation == metadata.correlation);
    CHECK(decoded.metadata.contract_id == metadata.contract_id);
    CHECK(decoded.payload_size == sizeof(payload) && decoded.consumed == sizeof(k_golden));
    CHECK(same(decoded.payload, payload, sizeof(payload)));
    written = aether_wire_encode(metadata, payload, sizeof(payload), encoded, sizeof(encoded), 3);
    CHECK(written.status == AETHER_WIRE_OK && written.size == sizeof(k_golden));
    CHECK(same(encoded, k_golden, sizeof(k_golden)));
    for (i = 0; i < sizeof(short_output); ++i)
    {
        short_output[i] = 0xa5;
    }
    written = aether_wire_encode(metadata, payload, sizeof(payload), short_output,
                                 sizeof(short_output), 3);
    CHECK(written.status == AETHER_WIRE_INSUFFICIENT_CAPACITY && written.size == 0);
    for (i = 0; i < sizeof(short_output); ++i)
    {
        CHECK(short_output[i] == 0xa5);
    }
    CHECK(aether_stream_init(&first, first_storage, sizeof(first_storage), 3) ==
          AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_init(&second, second_storage, sizeof(second_storage), 3) ==
          AETHER_STREAM_PROGRESS);
    fed = aether_stream_feed(&first, k_golden, 7, 7);
    CHECK(fed.status == AETHER_STREAM_PROGRESS && fed.consumed == 7);
    for (i = 0; i < sizeof(k_golden); ++i)
    {
        fed = aether_stream_feed(&second, k_golden + i, 1, 1);
        CHECK(fed.consumed == 1);
        CHECK(fed.status ==
              (i + 1 == sizeof(k_golden) ? AETHER_STREAM_FRAME_READY : AETHER_STREAM_PROGRESS));
    }
    CHECK(same(fed.frame.payload, payload, sizeof(payload)));
    CHECK(aether_stream_buffered(&first) == 7);
    fed = aether_stream_feed(&first, k_golden + 7, sizeof(k_golden) - 7, sizeof(k_golden));
    CHECK(fed.status == AETHER_STREAM_FRAME_READY && fed.consumed == sizeof(k_golden) - 7);
    CHECK(same(fed.frame.payload, payload, sizeof(payload)));
    fed = aether_stream_feed(&second, k_golden, sizeof(k_golden), sizeof(k_golden));
    CHECK(fed.status == AETHER_STREAM_FRAME_READY && fed.consumed == 0);
    CHECK(aether_stream_reset(&first) == AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_buffered(&second) == sizeof(k_golden));
    CHECK(aether_stream_consume(&second) == AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_buffered(&second) == 0);

    for (i = 0; i < sizeof(k_golden); ++i)
    {
        damaged[i] = k_golden[i];
    }
    damaged[sizeof(damaged) - 1] ^= 1u;
    decoded = aether_wire_decode(damaged, sizeof(damaged), 3);
    CHECK(decoded.status == AETHER_WIRE_INTEGRITY_FAILURE);
    fed = aether_stream_feed(&first, damaged, sizeof(damaged), sizeof(damaged));
    CHECK(fed.status == AETHER_STREAM_PROGRESS && fed.rejected == 1);
    fed = aether_stream_feed(&first, k_golden, sizeof(k_golden), sizeof(k_golden));
    CHECK(fed.status == AETHER_STREAM_FRAME_READY);
    CHECK(same(fed.frame.payload, payload, sizeof(payload)));
    CHECK(aether_stream_consume(&first) == AETHER_STREAM_PROGRESS);
    fed = aether_stream_feed(&first, k_golden, 10, 10);
    CHECK(fed.status == AETHER_STREAM_PROGRESS && fed.consumed == 10);
    CHECK(aether_stream_reset(&first) == AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_buffered(&first) == 0);
    fed = aether_stream_feed(&first, k_golden, sizeof(k_golden), sizeof(k_golden));
    CHECK(fed.status == AETHER_STREAM_FRAME_READY);
    CHECK(aether_stream_consume(&first) == AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_buffered(&first) == 0 && aether_stream_buffered(&second) == 0);
}

__attribute__((noreturn)) void reset_handler(void)
{
    uint32_t* destination;
    uint32_t* source = &__data_load__;
    for (destination = &__data_start__; destination != &__data_end__; ++destination)
    {
        *destination = *source++;
    }
    for (destination = &__bss_start__; destination != &__bss_end__; ++destination)
    {
        *destination = 0;
    }
    run_checks();
    finish(0);
}

__asm__(".section .vectors,\"a\",%progbits\n"
        ".word 0x20004000\n"
        ".word reset_handler\n"
        ".previous\n");

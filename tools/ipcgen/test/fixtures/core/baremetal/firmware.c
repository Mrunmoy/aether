/* SPDX-License-Identifier: MIT */
/* Startup/semihosting adapted from protocol/examples/baremetal/firmware.c. */
#include "floats_core.h"
#include "golden_vectors.h"
#include "labels_core.h"
#include "telemetry_core.h"

#include <string.h>

extern uint32_t __stack_bottom__, __stack_top__;
extern uint32_t __data_start__, __data_end__, __data_load__, __bss_start__, __bss_end__;
static void semihost(uint32_t operation, const void* argument)
{
    register uint32_t operation_register __asm__("r0") = operation;
    register const void* argument_register __asm__("r1") = argument;
    __asm__ volatile("bkpt 0xab" : "+r"(operation_register) : "r"(argument_register) : "memory");
}
__attribute__((noreturn)) static void finish(uint32_t code)
{
    const uint32_t arguments[] = {0x20026u, code};
    semihost(4, code == 0 ? "AETHER GENERATED C99 CORTEX-M0 PASS\n"
                          : "AETHER GENERATED C99 CORTEX-M0 FAIL\n");
    semihost(0x20, arguments);
    for (;;)
    {
    }
}
static void check(int condition, uint32_t line)
{
    if (!condition)
        finish(line);
}
#define CHECK(value) check((value), __LINE__)
struct application
{
    unsigned calls;
    unsigned notifications;
};
static uint32_t exchange(void* context, const telemetry_exchange_request* request,
                         telemetry_exchange_response* response)
{
    struct application* app = (struct application*)context;
    size_t i;
    ++app->calls;
    response->result = request->value;
    for (i = 0; i < response->result.samples.size; ++i)
        response->result.samples.values[i] = (uint16_t)(response->result.samples.values[i] + 1u);
    return 7;
}
static void ready(void* context, const telemetry_ready_notification* notification)
{
    struct application* app = (struct application*)context;
    CHECK(notification->value.samples.size == 1 && notification->value.samples.values[0] == 99);
    ++app->notifications;
}
static void feed(aether_lite_context* runtime, const uint8_t* bytes, size_t size)
{
    size_t i;
    for (i = 0; i < size; ++i)
    {
        const aether_lite_feed_result result = aether_lite_feed(runtime, bytes + i, 1, 1, 1);
        CHECK(result.consumed == 1);
    }
}
static void compare_and_drain(aether_lite_context* runtime, const uint8_t* expected, size_t size)
{
    size_t i;
    for (i = 0; i < size; ++i)
    {
        aether_lite_tx_result view = aether_lite_tx_view(runtime);
        CHECK(view.status == AETHER_LITE_OK && view.size == size - i);
        CHECK(view.data[0] == expected[i]);
        CHECK(aether_lite_tx_consume(runtime, 1) == AETHER_LITE_OK);
    }
    CHECK(aether_lite_tx_view(runtime).size == 0);
}
static void text_checks(void)
{
    static const uint8_t golden[10] = {8, 0, 0xf0, 0x90, 0x80, 0x80, 0xf4, 0x8f, 0xbf, 0xbf};
    static const uint8_t empty[2] = {0, 0};
    static const uint8_t malformed[][6] = {{1, 0, 0x80},
                                           {2, 0, 0xc0, 0x80},
                                           {3, 0, 0xe0, 0x80, 0x80},
                                           {3, 0, 0xed, 0xa0, 0x80},
                                           {4, 0, 0xf4, 0x90, 0x80, 0x80},
                                           {4, 0, 0xf0, 0x80, 0x80, 0x80},
                                           {1, 0, 0xf5},
                                           {2, 0, 0xe2, 0x82},
                                           {2, 0, 0xc2, 0x41},
                                           {9, 0},
                                           {1, 1},
                                           {2, 0, 'a'},
                                           {0, 0, 'a'}};
    static const uint8_t sizes[] = {3, 4, 5, 5, 6, 6, 3, 4, 4, 2, 2, 3, 3};
    labels_text value;
    uint8_t encoded[10];
    size_t written = 99;
    CHECK(labels_decode_text(empty, sizeof(empty), &value) == LABELS_OK);
    CHECK(value.label.size == 0);
    CHECK(labels_encode_text(&value, encoded, sizeof(encoded), &written) == LABELS_OK);
    CHECK(written == 2 && encoded[0] == 0 && encoded[1] == 0);
    CHECK(labels_decode_text(golden, sizeof(golden), &value) == LABELS_OK);
    CHECK(value.label.size == 8);
    CHECK(labels_encode_text(&value, encoded, sizeof(encoded), &written) == LABELS_OK);
    CHECK(written == sizeof(golden));
    for (size_t i = 0; i < sizeof(golden); ++i)
        CHECK(encoded[i] == golden[i]);
    for (size_t n = 0; n < sizeof(sizes); ++n)
    {
        CHECK(labels_decode_text(malformed[n], sizes[n], &value) != LABELS_OK);
        CHECK(value.label.size == 8);
        for (size_t i = 0; i < 8; ++i)
            CHECK(value.label.values[i] == golden[i + 2]);
    }
    written = 99;
    CHECK(labels_encode_text(&value, encoded, 9, &written) == LABELS_CAPACITY);
    CHECK(written == 99);
    for (size_t i = 0; i < sizeof(golden); ++i)
        CHECK(encoded[i] == golden[i]);
    value.label.size = 1;
    value.label.values[0] = 0x80;
    CHECK(labels_encode_text(&value, encoded, sizeof(encoded), &written) == LABELS_VALUE);
    CHECK(written == 99);
    for (size_t i = 0; i < sizeof(golden); ++i)
        CHECK(encoded[i] == golden[i]);
}
static void float_checks(void)
{
    /* -0.0f, +infinity; no floating arithmetic or integer conversion. */
    static const uint8_t golden[12] = {0, 0, 0, 0x80, 0, 0, 0, 0, 0, 0, 0xf0, 0x7f};
    floats_sample sample;
    uint8_t encoded[12];
    size_t size = 99;
    CHECK(floats_decode_sample(golden, sizeof(golden), &sample) == FLOATS_OK);
    CHECK(floats_encode_sample(&sample, encoded, sizeof(encoded), &size) == FLOATS_OK);
    CHECK(size == sizeof(golden));
    for (size_t i = 0; i < size; ++i)
        CHECK(encoded[i] == golden[i]);
    CHECK(floats_decode_sample(golden, sizeof(golden) - 1u, &sample) == FLOATS_MALFORMED);
    size = 99;
    CHECK(floats_encode_sample(&sample, encoded, sizeof(encoded) - 1u, &size) == FLOATS_CAPACITY);
    CHECK(size == 99);
    for (size_t i = 0; i < sizeof(golden); ++i)
        CHECK(encoded[i] == golden[i]);
}
static void run_checks(void)
{
    aether_lite_context runtime;
    aether_lite_registration registrations[2];
    uint8_t rx[100], tx[100], response[64];
    struct application app = {0, 0};
    telemetry_handlers handlers = {&app, exchange, ready};
    aether_lite_config config = {77,         64, registrations, 2,        rx,
                                 sizeof(rx), tx, sizeof(tx),    response, sizeof(response)};
    telemetry_ready_notification notification = {0};
    CHECK(aether_lite_init(&runtime, config) == AETHER_LITE_OK);
    CHECK(aether_lite_require_negotiation(&runtime) == AETHER_LITE_OK);
    CHECK(telemetry_register_service(&runtime, &handlers) == AETHER_LITE_OK);
    CHECK(telemetry_register_ready(&runtime, &handlers) == AETHER_LITE_OK);
    feed(&runtime, k_offer, sizeof(k_offer));
    CHECK(app.calls == 0);
    compare_and_drain(&runtime, k_ack, sizeof(k_ack));
    feed(&runtime, k_request, sizeof(k_request));
    CHECK(app.calls == 1);
    {
        aether_lite_feed_result blocked =
            aether_lite_feed(&runtime, k_request, sizeof(k_request), sizeof(k_request), 1);
        CHECK(blocked.status == AETHER_LITE_BACKPRESSURE && blocked.consumed == 0 &&
              app.calls == 1);
    }
    compare_and_drain(&runtime, k_response, sizeof(k_response));
    CHECK(app.calls == 1);
    feed(&runtime, k_empty_request, sizeof(k_empty_request));
    compare_and_drain(&runtime, k_empty_response, sizeof(k_empty_response));
    feed(&runtime, k_max_request, sizeof(k_max_request));
    compare_and_drain(&runtime, k_max_response, sizeof(k_max_response));
    CHECK(app.calls == 3);
    feed(&runtime, k_bad_request, sizeof(k_bad_request));
    compare_and_drain(&runtime, k_bad_response, sizeof(k_bad_response));
    CHECK(app.calls == 3);
    feed(&runtime, k_notification, sizeof(k_notification));
    CHECK(app.notifications == 1 && aether_lite_tx_view(&runtime).size == 0);
    notification.value.samples.size = 1;
    notification.value.samples.values[0] = 99;
    CHECK(telemetry_send_ready(&runtime, &notification) == AETHER_LITE_OK);
    CHECK(telemetry_send_ready(&runtime, &notification) == AETHER_LITE_BACKPRESSURE);
    compare_and_drain(&runtime, k_notification, sizeof(k_notification));
    CHECK(aether_lite_unregister(&runtime, TELEMETRY_SERVICE_ID) == AETHER_LITE_OK);
    CHECK(aether_lite_unregister(&runtime, 100) == AETHER_LITE_OK);
    CHECK(aether_lite_shutdown(&runtime) == AETHER_LITE_OK);
}
/* Snapshot includes this function's own frame, but excludes reporting/exit below.
 * Sentinel scanning measures overwritten stack bytes, not untouched reservations
 * or an analytical worst-case bound. Interrupt/exception stress is not modeled. */
static uint32_t stack_high_water(void)
{
    uintptr_t cursor = (uintptr_t)&__stack_bottom__;
    const uintptr_t top = (uintptr_t)&__stack_top__;
    while (cursor < top && *(const volatile uint32_t*)cursor == UINT32_C(0xa5a5a5a5))
        cursor += sizeof(uint32_t);
    return (uint32_t)(top - cursor);
}
static void print_number(const char* label, uint32_t value)
{
    char digits[12];
    unsigned index = sizeof(digits) - 1u;
    digits[index] = '\0';
    do
    {
        digits[--index] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0);
    semihost(4, label);
    semihost(4, digits + index);
    semihost(4, "\n");
}
__attribute__((noreturn, used, noinline)) void boot_entry(void)
{
    uint32_t* destination;
    uint32_t* source = &__data_load__;
    for (destination = &__data_start__; destination != &__data_end__; ++destination)
        *destination = *source++;
    for (destination = &__bss_start__; destination != &__bss_end__; ++destination)
        *destination = 0;
    run_checks();
    float_checks();
    text_checks();
    {
        const uint32_t capacity =
            (uint32_t)((uintptr_t)&__stack_top__ - (uintptr_t)&__stack_bottom__);
        const uint32_t used = stack_high_water();
        CHECK(used > 0 && used <= capacity - 64u);
        print_number("STACK_CAPACITY_BYTES=", capacity);
        print_number("STACK_HIGH_WATER_BYTES=", used);
        semihost(4, "STACK_SCOPE=boot_and_generated_checks_plus_sampler_excludes_reporting\n");
    }
    finish(0);
}
/* No C prologue, calls or stack writes occur before painting. Reset starts with
 * MSP at __stack_top__; only registers are used until boot_entry is entered. */
__asm__(".syntax unified\n"
        ".thumb\n"
        ".section .text.reset_handler,\"ax\",%progbits\n"
        ".global reset_handler\n"
        ".type reset_handler,%function\n"
        ".thumb_func\n"
        "reset_handler:\n"
        "cpsid i\n"
        "ldr r0, =__stack_bottom__\n"
        "ldr r1, =__stack_top__\n"
        "ldr r2, =0xa5a5a5a5\n"
        "1: str r2, [r0]\n"
        "adds r0, #4\n"
        "cmp r0, r1\n"
        "blo 1b\n"
        "b boot_entry\n"
        ".size reset_handler, .-reset_handler\n"
        ".previous\n");
__asm__(".section .vectors,\"a\",%progbits\n"
        ".word __stack_top__\n"
        ".word reset_handler\n"
        ".previous\n");

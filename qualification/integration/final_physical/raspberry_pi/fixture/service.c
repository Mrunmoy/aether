/* SPDX-License-Identifier: MIT */
/* Blocking host test driver only. The public lite runtime remains caller-driven. */
#include "echo_core.h"

#include <unistd.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
extern void pipeline_copy(const uint8_t*, uint16_t, uint8_t*);
extern void pipeline_finish(void);
static unsigned calls, notices;
static uint32_t notice_value;
static uint32_t copy(void* context, const echo_copy_request* request, echo_copy_response* response)
{
    (void)context;
    ++calls;
    response->result.size = request->data.size;
    pipeline_copy(request->data.values, request->data.size, response->result.values);
    return 7;
}
static void note(void* context, const echo_note_notification* value)
{
    (void)context;
    ++notices;
    notice_value = value->value;
}
static int flush(aether_lite_context* runtime)
{
    for (;;)
    {
        aether_lite_tx_result tx = aether_lite_tx_view(runtime);
        ssize_t count;
        size_t size;
        if (tx.status != AETHER_LITE_OK)
            return 0;
        if (tx.size == 0)
            return 1;
        size = tx.size > 2 ? 2 : tx.size;
        count = write(STDOUT_FILENO, tx.data, size);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0 || aether_lite_tx_consume(runtime, (size_t)count) != AETHER_LITE_OK)
            return 0;
    }
}
int main(void)
{
    aether_lite_context runtime;
    aether_lite_registration registrations[2];
    uint8_t rx[100], tx[100], scratch[64], input[3];
    aether_lite_config config = {77,         64, registrations, 2,       rx,
                                 sizeof(rx), tx, sizeof(tx),    scratch, sizeof(scratch)};
    echo_handlers handlers = {NULL, copy, note};
    unsigned echoed = 0;
    if (aether_lite_init(&runtime, config) != AETHER_LITE_OK ||
        aether_lite_require_negotiation(&runtime) != AETHER_LITE_OK ||
        echo_register_service(&runtime, &handlers) != AETHER_LITE_OK ||
        echo_register_note(&runtime, &handlers) != AETHER_LITE_OK)
        return 1;
    for (;;)
    {
        ssize_t count;
        size_t offset = 0;
        if (!flush(&runtime))
            return 2;
        count = read(STDIN_FILENO, input, sizeof(input));
        if (count < 0 && errno == EINTR)
            continue;
        if (count == 0 || (count < 0 && errno == EIO))
            break;
        if (count < 0)
            return 3;
        while (offset < (size_t)count)
        {
            aether_lite_feed_result fed = aether_lite_feed(
                &runtime, input + offset, (size_t)count - offset, (size_t)count - offset, 1);
            if (fed.consumed == 0 && fed.status != AETHER_LITE_BACKPRESSURE)
                return 4;
            offset += fed.consumed;
            if (!flush(&runtime))
                return 5;
            if (echoed < notices)
            {
                echo_note_notification value = {notice_value};
                if (echo_send_note(&runtime, &value) != AETHER_LITE_OK || !flush(&runtime))
                    return 6;
                echoed = notices;
            }
        }
    }
    pipeline_finish();
    fprintf(stderr, "calls=%u notifications=%u\n", calls, notices);
    return aether_lite_shutdown(&runtime) == AETHER_LITE_OK ? 0 : 7;
}

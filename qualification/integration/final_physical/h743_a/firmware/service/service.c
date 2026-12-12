/* SPDX-License-Identifier: MIT */
#include "service.h"

#include <string.h>
extern int aether_dma_copy(const uint8_t*, uint8_t*, uint32_t);
/* calls, notices, echoed, RX bytes, TX bytes, parser rejects, idle resets, elapsed ms, TX stalls */
static uint32_t copy(void* context, const echo_copy_request* request, echo_copy_response* response)
{
    h743_uart_fixture* f = context;
    ++f->counters[0];
    response->result.size = request->data.size;
    if (aether_dma_copy(request->data.values, response->result.values, request->data.size) != 0)
    {
        f->failed = 1;
        return 99;
    }
    return 7;
}
static void snapshot(h743_uart_fixture* f, uint32_t* output)
{
    f->counters[7] = f->now_ms - f->start_ms;
    memcpy(output, f->counters, sizeof(f->counters));
}
static uint32_t stats(void* context, const echo_stats_request* request,
                      echo_stats_response* response)
{
    (void)request;
    response->counters.size = 9;
    snapshot(context, response->counters.values);
    return 0;
}
static uint32_t finish(void* context, const echo_finish_request* request,
                       echo_finish_response* response)
{
    h743_uart_fixture* f = context;
    (void)request;
    response->counters.size = 9;
    snapshot(f, response->counters.values);
    f->finishing = 1;
    return 0;
}
static void note(void* context, const echo_note_notification* value)
{
    h743_uart_fixture* f = context;
    ++f->counters[1];
    if (f->note_pending)
        f->failed = 1;
    f->note_pending = 1;
    f->note_value = value->value;
}
int h743_uart_fixture_init(h743_uart_fixture* f, uint32_t now_ms)
{
    aether_lite_config config;
    if (!f)
        return -1;
    memset(f, 0, sizeof(*f));
    f->start_ms = now_ms;
    config = (aether_lite_config){77,
                                  64,
                                  f->registrations,
                                  2,
                                  f->rx,
                                  sizeof(f->rx),
                                  f->tx,
                                  sizeof(f->tx),
                                  f->scratch,
                                  sizeof(f->scratch)};
    f->handlers = (echo_handlers){f, copy, stats, finish, note};
    return aether_lite_init(&f->runtime, config) == AETHER_LITE_OK &&
                   aether_lite_require_negotiation(&f->runtime) == AETHER_LITE_OK &&
                   echo_register_service(&f->runtime, &f->handlers) == AETHER_LITE_OK &&
                   echo_register_note(&f->runtime, &f->handlers) == AETHER_LITE_OK
               ? 0
               : -1;
}
int h743_uart_fixture_progress(h743_uart_fixture* f, h743_uart_io io, uint32_t now_ms)
{
    unsigned budget;
    if (!f || !io.read || !io.write || f->failed)
        return -1;
    f->now_ms = now_ms;
    /* Finite fixture lifetime and idle parser reset, with wrap-safe uint32 deltas. */
    if ((uint32_t)(now_ms - f->start_ms) > 36000000u)
        return -1;
    if (f->rx_active && (uint32_t)(now_ms - f->last_rx_ms) >= 250u)
    {
        if (aether_lite_reset_rx(&f->runtime) != AETHER_LITE_OK)
            return -1;
        ++f->counters[6];
        f->rx_active = 0;
    }
    for (budget = 0; budget < 16; ++budget)
    {
        aether_lite_tx_result tx = aether_lite_tx_view(&f->runtime);
        int result;
        if (tx.status != AETHER_LITE_OK)
            return -1;
        if (tx.size)
        {
            result = io.write(io.context, tx.data[0]);
            if (result < 0)
                return -1;
            if (!result)
            {
                ++f->counters[8];
                return 0;
            }
            if (result != 1 || aether_lite_tx_consume(&f->runtime, 1) != AETHER_LITE_OK)
                return -1;
            ++f->counters[4];
            continue;
        }
        if (f->finishing)
            return aether_lite_shutdown(&f->runtime) == AETHER_LITE_OK ? 1 : -1;
        if (f->note_pending)
        {
            echo_note_notification value = {f->note_value};
            if (echo_send_note(&f->runtime, &value) != AETHER_LITE_OK)
                return -1;
            f->note_pending = 0;
            ++f->counters[2];
            continue;
        }
        {
            uint8_t byte;
            aether_lite_feed_result fed;
            result = io.read(io.context, &byte);
            if (result < 0)
                return -1;
            if (!result)
                return 0;
            if (result != 1)
                return -1;
            ++f->counters[3];
            f->rx_active = 1;
            f->last_rx_ms = now_ms;
            fed = aether_lite_feed(&f->runtime, &byte, 1, 1, 1);
            if (fed.consumed != 1 ||
                (fed.status != AETHER_LITE_OK && fed.status != AETHER_LITE_BACKPRESSURE))
                return -1;
            if (fed.rejected > UINT32_MAX - f->counters[5])
                return -1;
            f->counters[5] += (uint32_t)fed.rejected;
        }
    }
    return f->failed ? -1 : 0;
}

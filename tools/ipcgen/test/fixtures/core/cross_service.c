#include "cross_service.h"

#include <stdlib.h>
static aether_lite_context runtime;
static aether_lite_registration registrations[2];
static uint8_t rx[100], tx[100], scratch[64];
static unsigned calls, notifications;
static uint32_t exchange(void* context, const telemetry_exchange_request* request,
                         telemetry_exchange_response* response)
{
    size_t i;
    (void)context;
    ++calls;
    response->result = request->value;
    for (i = 0; i < response->result.samples.size; ++i)
        response->result.samples.values[i] = (uint16_t)(response->result.samples.values[i] + 1u);
    return 7;
}
static void ready(void* context, const telemetry_ready_notification* notification)
{
    (void)context;
    if (notification->value.samples.size == 1 && notification->value.samples.values[0] == 99)
        ++notifications;
}
static telemetry_handlers handlers = {NULL, exchange, ready};
void cross_init(void)
{
    aether_lite_config config = {77,         64, registrations, 2,       rx,
                                 sizeof(rx), tx, sizeof(tx),    scratch, sizeof(scratch)};
    calls = 0;
    notifications = 0;
    if (aether_lite_init(&runtime, config) != AETHER_LITE_OK ||
        aether_lite_require_negotiation(&runtime) != AETHER_LITE_OK ||
        telemetry_register_service(&runtime, &handlers) != AETHER_LITE_OK ||
        telemetry_register_ready(&runtime, &handlers) != AETHER_LITE_OK)
        abort();
}
aether_lite_context* cross_runtime(void)
{
    return &runtime;
}
unsigned cross_calls(void)
{
    return calls;
}
unsigned cross_notifications(void)
{
    return notifications;
}

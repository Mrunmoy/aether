/* SPDX-License-Identifier: MIT */
#include "temperature_device.h"

#include <string.h>
static uint32_t read_temperature(void* context, const temperature_read_request* request,
                                 temperature_read_response* response)
{
    (void)context;
    /* Device model: replace this value with a bounded application-owned sample.
     * The generated dispatcher already validated UTF-8 and byte capacity. */
    response->celsius = 23.5f;
    response->sensor_name.size = request->requested_name.size;
    memcpy(response->sensor_name.values, request->requested_name.values,
           request->requested_name.size);
    return 0;
}
aether_lite_status temperature_device_init(temperature_device* device)
{
    const aether_lite_config config = {77,
                                       48,
                                       device->registrations,
                                       1,
                                       device->rx,
                                       sizeof(device->rx),
                                       device->tx,
                                       sizeof(device->tx),
                                       device->response,
                                       sizeof(device->response)};
    aether_lite_status status = aether_lite_init(&device->runtime, config);
    if (status != AETHER_LITE_OK)
        return status;
    status = aether_lite_require_negotiation(&device->runtime);
    if (status != AETHER_LITE_OK)
        return status;
    device->handlers.context = device;
    device->handlers.read = read_temperature;
    return temperature_register_service(&device->runtime, &device->handlers);
}
aether_lite_status temperature_device_stop(temperature_device* device)
{
    aether_lite_status status = aether_lite_unregister(&device->runtime, TEMPERATURE_SERVICE_ID);
    if (status != AETHER_LITE_OK)
        return status;
    return aether_lite_shutdown(&device->runtime);
}

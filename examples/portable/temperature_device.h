/* SPDX-License-Identifier: MIT */
#ifndef AETHER_EXAMPLE_TEMPERATURE_DEVICE_H
#define AETHER_EXAMPLE_TEMPERATURE_DEVICE_H
#include "temperature_core.h"
#ifdef __cplusplus
extern "C"
{
#endif
    /* Entire C99 service state is caller-owned and must outlive all byte I/O. */
    typedef struct temperature_device
    {
        aether_lite_context runtime;
        aether_lite_registration registrations[1];
        uint8_t rx[84], tx[84], response[64];
        temperature_handlers handlers;
    } temperature_device;
    aether_lite_status temperature_device_init(temperature_device* device);
    aether_lite_status temperature_device_stop(temperature_device* device);
#ifdef __cplusplus
}
#endif
#endif

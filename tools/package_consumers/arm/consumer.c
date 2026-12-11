/* SPDX-License-Identifier: MIT */
#include "aether/lite.h"
#include "aether/wire.h"
#define CHECK(test)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(test))                                                                               \
            return __LINE__;                                                                       \
    } while (0)
static uint32_t echo(void* context, aether_wire_kind kind, const uint8_t* request, size_t size,
                     uint8_t* response, size_t capacity, size_t* written)
{
    (void)context;
    if (kind != AETHER_WIRE_REQUEST || size != 1 || capacity < 1)
        return 1;
    response[0] = request[0];
    *written = 1;
    return 0;
}
int c_sdk_check(void)
{
    aether_lite_context service;
    aether_lite_registration registrations[1];
    uint8_t rx[68], tx[68], response[32], wire[68];
    const uint8_t value = 23;
    const aether_lite_config config = {77,         32, registrations, 1,        rx,
                                       sizeof(rx), tx, sizeof(tx),    response, sizeof(response)};
    const aether_wire_metadata metadata = {AETHER_WIRE_REQUEST, 77, 9, 42};
    const aether_wire_encode_result encoded =
        aether_wire_encode(metadata, &value, 1, wire, sizeof(wire), 32);
    aether_lite_tx_result output;
    aether_wire_decode_result decoded;
    CHECK(encoded.status == AETHER_WIRE_OK);
    CHECK(aether_lite_init(&service, config) == AETHER_LITE_OK);
    CHECK(aether_lite_register(&service, 42, echo, 0) == AETHER_LITE_OK);
    for (size_t index = 0; index < encoded.size; ++index)
    {
        const aether_lite_feed_result fed = aether_lite_feed(&service, wire + index, 1, 1, 1);
        CHECK(fed.consumed == 1 && fed.rejected == 0);
        CHECK(fed.status == AETHER_LITE_OK || fed.status == AETHER_LITE_BACKPRESSURE);
    }
    output = aether_lite_tx_view(&service);
    CHECK(output.status == AETHER_LITE_OK && output.size != 0);
    decoded = aether_wire_decode(output.data, output.size, 32);
    CHECK(decoded.status == AETHER_WIRE_OK && decoded.metadata.kind == AETHER_WIRE_RESPONSE);
    CHECK(decoded.metadata.generation == 77 && decoded.metadata.correlation == 9 &&
          decoded.metadata.contract_id == 42);
    CHECK(decoded.payload_size == 5 && decoded.payload[0] == 0 && decoded.payload[4] == value);
    CHECK(aether_lite_tx_consume(&service, output.size) == AETHER_LITE_OK);
    CHECK(aether_lite_unregister(&service, 42) == AETHER_LITE_OK);
    CHECK(aether_lite_shutdown(&service) == AETHER_LITE_OK);
    return 0;
}
#ifdef AETHER_SDK_C_ONLY
int sdk_check(void)
{
    return c_sdk_check();
}
#endif

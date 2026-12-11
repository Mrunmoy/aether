/* SPDX-License-Identifier: MIT */
#include "aether/lite.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int condition, int line)
{
    if (!condition)
    {
        fprintf(stderr, "C service check failed at line %d\n", line);
        exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

typedef struct handler_state
{
    size_t calls;
    size_t notifications;
    int invalid_length;
    int reserved_status;
    uint8_t increment;
} handler_state;

typedef struct fixture
{
    aether_lite_context runtime;
    aether_lite_registration registrations[2];
    uint8_t rx[68];
    uint8_t tx[68];
    uint8_t response[32];
    handler_state handler;
} fixture;

static uint32_t handle(void* opaque, aether_wire_kind kind, const uint8_t* request,
                       size_t request_size, uint8_t* response, size_t response_capacity,
                       size_t* response_size)
{
    handler_state* state = (handler_state*)opaque;
    size_t i;
    ++state->calls;
    if (kind == AETHER_WIRE_NOTIFICATION)
    {
        ++state->notifications;
        CHECK(response == NULL && response_capacity == 0);
        *response_size = state->invalid_length ? 1u : 0u;
        return 0;
    }
    if (state->invalid_length)
    {
        *response_size = response_capacity + 1;
        return 0;
    }
    if (state->reserved_status)
    {
        return UINT32_C(0x800000ff);
    }
    CHECK(request_size <= response_capacity);
    for (i = 0; i < request_size; ++i)
    {
        response[i] = (uint8_t)(request[i] + state->increment);
    }
    *response_size = request_size;
    return 7;
}

static aether_lite_config configuration(fixture* state)
{
    aether_lite_config config = {11,
                                 32,
                                 state->registrations,
                                 2,
                                 state->rx,
                                 sizeof(state->rx),
                                 state->tx,
                                 sizeof(state->tx),
                                 state->response,
                                 sizeof(state->response)};
    return config;
}
static void initialize(fixture* state, uint8_t increment)
{
    *state = (fixture){0};
    state->handler.increment = increment;
    CHECK(aether_lite_init(&state->runtime, configuration(state)) == AETHER_LITE_OK);
    CHECK(aether_lite_register(&state->runtime, 42, handle, &state->handler) == AETHER_LITE_OK);
}
static size_t request(uint8_t* output, aether_wire_kind kind, uint64_t generation,
                      uint64_t correlation, uint32_t contract)
{
    const uint8_t payload[4] = {1, 2, 3, 4};
    aether_wire_metadata metadata = {kind, generation, correlation, contract};
    aether_wire_encode_result result =
        aether_wire_encode(metadata, payload, sizeof(payload), output, 68, 32);
    CHECK(result.status == AETHER_WIRE_OK);
    return result.size;
}
static uint32_t remote_status(aether_lite_context* context, uint64_t correlation,
                              size_t expected_payload)
{
    aether_lite_tx_result pending = aether_lite_tx_view(context);
    aether_wire_decode_result decoded = aether_wire_decode(pending.data, pending.size, 32);
    CHECK(pending.status == AETHER_LITE_OK && pending.size != 0);
    CHECK(decoded.status == AETHER_WIRE_OK && decoded.metadata.kind == AETHER_WIRE_RESPONSE);
    CHECK(decoded.metadata.generation == 11 && decoded.metadata.correlation == correlation);
    CHECK(decoded.payload_size == expected_payload && expected_payload >= 4);
    return (uint32_t)decoded.payload[0] | ((uint32_t)decoded.payload[1] << 8) |
           ((uint32_t)decoded.payload[2] << 16) | ((uint32_t)decoded.payload[3] << 24);
}
static void drain(aether_lite_context* context)
{
    aether_lite_tx_result pending = aether_lite_tx_view(context);
    CHECK(pending.status == AETHER_LITE_OK);
    CHECK(aether_lite_tx_consume(context, pending.size) == AETHER_LITE_OK);
    CHECK(aether_lite_tx_view(context).size == 0);
}

static void negotiation_checks(void)
{
    fixture state;
    uint8_t frame[68];
    uint8_t offer_bytes[12];
    aether_negotiation_offer offer = {2, 2, 16};
    aether_wire_metadata control = {AETHER_WIRE_REQUEST, 11, 900, AETHER_NEGOTIATION_CONTRACT};
    aether_wire_encode_result encoded;
    aether_lite_tx_result pending;
    aether_wire_decode_result ack;
    size_t length;
    initialize(&state, 1);
    CHECK(aether_lite_register(&state.runtime, 0, handle, &state.handler) ==
          AETHER_LITE_INVALID_ARGUMENT);
    CHECK(aether_lite_require_negotiation(&state.runtime) == AETHER_LITE_OK);
    CHECK(aether_lite_require_negotiation(&state.runtime) == AETHER_LITE_BUSY);
    CHECK(aether_lite_send_notification(&state.runtime, 42, NULL, 0) == AETHER_LITE_NOT_NEGOTIATED);
    length = request(frame, AETHER_WIRE_REQUEST, 11, 1, 42);
    CHECK(aether_lite_feed(&state.runtime, frame, length, length, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    CHECK(remote_status(&state.runtime, 1, 4) == AETHER_LITE_REMOTE_NEGOTIATION_REQUIRED);
    CHECK(state.handler.calls == 0);
    drain(&state.runtime);
    CHECK(aether_negotiation_encode_offer(offer, offer_bytes, sizeof(offer_bytes)).status ==
          AETHER_NEGOTIATION_OK);
    encoded =
        aether_wire_encode(control, offer_bytes, sizeof(offer_bytes), frame, sizeof(frame), 32);
    CHECK(encoded.status == AETHER_WIRE_OK);
    CHECK(aether_lite_feed(&state.runtime, frame, encoded.size, encoded.size, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    pending = aether_lite_tx_view(&state.runtime);
    ack = aether_wire_decode(pending.data, pending.size, 32);
    CHECK(ack.status == AETHER_WIRE_OK && ack.metadata.contract_id == 0 &&
          ack.metadata.correlation == 900);
    CHECK(aether_negotiation_decode_ack(offer, ack.payload, ack.payload_size).status ==
          AETHER_NEGOTIATION_UNSUPPORTED_VERSION);
    drain(&state.runtime);
    offer.minimum_version = 1;
    offer.maximum_version = 1;
    CHECK(aether_negotiation_encode_offer(offer, offer_bytes, sizeof(offer_bytes)).status ==
          AETHER_NEGOTIATION_OK);
    encoded =
        aether_wire_encode(control, offer_bytes, sizeof(offer_bytes), frame, sizeof(frame), 32);
    CHECK(encoded.status == AETHER_WIRE_OK);
    CHECK(aether_lite_feed(&state.runtime, frame, encoded.size, encoded.size, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    pending = aether_lite_tx_view(&state.runtime);
    ack = aether_wire_decode(pending.data, pending.size, 32);
    CHECK(aether_negotiation_decode_ack(offer, ack.payload, ack.payload_size).max_payload == 16);
    CHECK(aether_lite_send_notification(&state.runtime, 42, NULL, 0) == AETHER_LITE_BACKPRESSURE);
    drain(&state.runtime);
    CHECK(aether_lite_feed(&state.runtime, frame, encoded.size, encoded.size, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    pending = aether_lite_tx_view(&state.runtime);
    ack = aether_wire_decode(pending.data, pending.size, 32);
    CHECK(aether_negotiation_decode_ack(offer, ack.payload, ack.payload_size).status ==
          AETHER_NEGOTIATION_OK);
    drain(&state.runtime);
    ++control.correlation;
    encoded =
        aether_wire_encode(control, offer_bytes, sizeof(offer_bytes), frame, sizeof(frame), 32);
    CHECK(encoded.status == AETHER_WIRE_OK);
    CHECK(aether_lite_feed(&state.runtime, frame, encoded.size, encoded.size, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    pending = aether_lite_tx_view(&state.runtime);
    ack = aether_wire_decode(pending.data, pending.size, 32);
    CHECK(aether_negotiation_decode_ack(offer, ack.payload, ack.payload_size).status ==
          AETHER_NEGOTIATION_BUSY);
    drain(&state.runtime);
    {
        uint8_t too_large[17] = {0};
        aether_wire_metadata metadata = {AETHER_WIRE_REQUEST, 11, 901, 42};
        CHECK(aether_lite_send_notification(&state.runtime, 42, too_large, sizeof(too_large)) ==
              AETHER_LITE_PAYLOAD_LIMIT);
        encoded =
            aether_wire_encode(metadata, too_large, sizeof(too_large), frame, sizeof(frame), 32);
        CHECK(encoded.status == AETHER_WIRE_OK);
        CHECK(aether_lite_feed(&state.runtime, frame, encoded.size, encoded.size, 1).status ==
              AETHER_LITE_BACKPRESSURE);
        CHECK(remote_status(&state.runtime, 901, 4) == AETHER_LITE_REMOTE_PAYLOAD_LIMIT);
        CHECK(state.handler.calls == 0);
        drain(&state.runtime);
    }
    {
        const uint8_t payload[2] = {71, 72};
        CHECK(aether_lite_send_notification(&state.runtime, 42, payload, sizeof(payload)) ==
              AETHER_LITE_OK);
        pending = aether_lite_tx_view(&state.runtime);
        ack = aether_wire_decode(pending.data, pending.size, 16);
        CHECK(ack.status == AETHER_WIRE_OK && ack.metadata.kind == AETHER_WIRE_NOTIFICATION);
        CHECK(ack.metadata.generation == 11 && ack.metadata.correlation == 0 &&
              ack.metadata.contract_id == 42);
        CHECK(ack.payload_size == 2 && ack.payload[0] == 71);
        CHECK(aether_lite_send_notification(&state.runtime, 42, NULL, 0) ==
              AETHER_LITE_BACKPRESSURE);
        CHECK(aether_lite_unregister(&state.runtime, 42) == AETHER_LITE_BUSY);
        CHECK(aether_lite_tx_view(&state.runtime).data == pending.data);
        drain(&state.runtime);
    }
    length = request(frame, AETHER_WIRE_REQUEST, 11, 902, 42);
    CHECK(aether_lite_feed(&state.runtime, frame, length, 10, 1).consumed == 10);
    CHECK(aether_lite_unregister(&state.runtime, 42) == AETHER_LITE_BUSY);
    CHECK(aether_lite_reset_rx(&state.runtime) == AETHER_LITE_OK);
    CHECK(aether_lite_unregister(&state.runtime, 42) == AETHER_LITE_OK);
    CHECK(aether_lite_unregister(&state.runtime, 42) == AETHER_LITE_UNKNOWN_CONTRACT);
    CHECK(aether_lite_feed(&state.runtime, frame, length, length, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    CHECK(remote_status(&state.runtime, 902, 4) == AETHER_LITE_REMOTE_UNKNOWN_CONTRACT);
    CHECK(state.handler.calls == 0);
    drain(&state.runtime);
    CHECK(aether_lite_register(&state.runtime, 42, handle, &state.handler) == AETHER_LITE_OK);
    CHECK(aether_lite_feed(&state.runtime, frame, length, length, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    CHECK(state.handler.calls == 1 && remote_status(&state.runtime, 902, 8) == 7);
    CHECK(aether_lite_shutdown(&state.runtime) == AETHER_LITE_OK);
    CHECK(aether_lite_unregister(&state.runtime, 42) == AETHER_LITE_BUSY);
    drain(&state.runtime);
    CHECK(aether_lite_unregister(&state.runtime, 42) == AETHER_LITE_OK);
    CHECK(aether_lite_send_notification(&state.runtime, 42, NULL, 0) == AETHER_LITE_STOPPED);
}

int main(void)
{
    negotiation_checks();
    fixture first;
    fixture second;
    uint8_t frame[68];
    size_t length;
    size_t i;
    initialize(&first, 1);
    initialize(&second, 9);
    CHECK(aether_lite_register(&first.runtime, 42, handle, &first.handler) ==
          AETHER_LITE_DUPLICATE_CONTRACT);
    CHECK(aether_lite_register(&first.runtime, 43, handle, &first.handler) == AETHER_LITE_OK);
    CHECK(aether_lite_register(&first.runtime, 44, handle, &first.handler) == AETHER_LITE_FULL);
    length = request(frame, AETHER_WIRE_REQUEST, 11, 123, 42);
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 0).consumed == 0);
    for (i = 0; i < length; ++i)
    {
        aether_lite_feed_result one = aether_lite_feed(&first.runtime, frame + i, length - i, 1, 1);
        aether_lite_feed_result two =
            aether_lite_feed(&second.runtime, frame + i, length - i, 1, 1);
        CHECK(one.consumed == 1 && two.consumed == 1);
        if (i + 1 != length)
        {
            CHECK(one.status == AETHER_LITE_OK && two.status == AETHER_LITE_OK);
            CHECK(first.handler.calls == 0 && second.handler.calls == 0);
        }
        else
        {
            CHECK(one.status == AETHER_LITE_BACKPRESSURE && two.status == AETHER_LITE_BACKPRESSURE);
            CHECK(one.frames == 1 && two.frames == 1);
        }
    }
    CHECK(first.handler.calls == 1 && second.handler.calls == 1);
    CHECK(remote_status(&first.runtime, 123, 8) == 7);
    CHECK(remote_status(&second.runtime, 123, 8) == 7);
    {
        aether_lite_tx_result pending = aether_lite_tx_view(&first.runtime);
        aether_wire_decode_result decoded = aether_wire_decode(pending.data, pending.size, 32);
        CHECK(decoded.payload[4] == 2);
        CHECK(aether_lite_tx_consume(&first.runtime, pending.size + 1) ==
              AETHER_LITE_INVALID_ARGUMENT);
        CHECK(aether_lite_tx_view(&first.runtime).size == pending.size);
        CHECK(aether_lite_tx_consume(&first.runtime, 7) == AETHER_LITE_OK);
        CHECK(aether_lite_tx_view(&first.runtime).data == pending.data + 7);
        CHECK(aether_lite_tx_view(&first.runtime).size == pending.size - 7);
        CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
              AETHER_LITE_BACKPRESSURE);
        CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).consumed == 0);
        CHECK(first.handler.calls == 1);
        drain(&first.runtime);
        pending = aether_lite_tx_view(&second.runtime);
        decoded = aether_wire_decode(pending.data, pending.size, 32);
        CHECK(decoded.payload[4] == 10);
        drain(&second.runtime);
    }
    {
        uint8_t notifications[80];
        length = request(frame, AETHER_WIRE_NOTIFICATION, 11, 0, 42);
        CHECK(length == 40);
        memcpy(notifications, frame, length);
        memcpy(notifications + length, frame, length);
        CHECK(aether_lite_feed(&first.runtime, notifications, sizeof(notifications),
                               sizeof(notifications), 1)
                  .consumed == length);
        CHECK(first.handler.notifications == 1 && aether_lite_tx_view(&first.runtime).size == 0);
        CHECK(aether_lite_feed(&first.runtime, notifications + length, length, length, 1).frames ==
              1);
        CHECK(first.handler.notifications == 2 && aether_lite_tx_view(&first.runtime).size == 0);
    }
    length = request(frame, AETHER_WIRE_REQUEST, 11, 124, 99);
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    CHECK(remote_status(&first.runtime, 124, 4) == AETHER_LITE_REMOTE_UNKNOWN_CONTRACT);
    CHECK(first.handler.calls == 3);
    drain(&first.runtime);
    length = request(frame, AETHER_WIRE_NOTIFICATION, 11, 0, 99);
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_UNKNOWN_CONTRACT);
    CHECK(aether_lite_tx_view(&first.runtime).size == 0);
    length = request(frame, AETHER_WIRE_REQUEST, 12, 1, 42);
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_STALE_GENERATION);
    length = request(frame, AETHER_WIRE_REQUEST, 11, 0, 42);
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_MALFORMED);
    length = request(frame, AETHER_WIRE_RESPONSE, 11, 1, 42);
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_MALFORMED);
    CHECK(first.handler.calls == 3);
    length = request(frame, AETHER_WIRE_REQUEST, 11, 125, 42);
    first.handler.invalid_length = 1;
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    CHECK(remote_status(&first.runtime, 125, 4) == AETHER_LITE_REMOTE_HANDLER_FAILURE);
    drain(&first.runtime);
    first.handler.invalid_length = 0;
    first.handler.reserved_status = 1;
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    CHECK(remote_status(&first.runtime, 125, 4) == AETHER_LITE_REMOTE_HANDLER_FAILURE);
    drain(&first.runtime);
    first.handler.reserved_status = 0;
    CHECK(aether_lite_feed(&first.runtime, frame, 17, 17, 1).status == AETHER_LITE_OK);
    CHECK(aether_lite_reset_rx(&first.runtime) == AETHER_LITE_OK);
    CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
          AETHER_LITE_BACKPRESSURE);
    {
        size_t queued = aether_lite_tx_view(&first.runtime).size;
        size_t calls = first.handler.calls;
        CHECK(aether_lite_shutdown(&first.runtime) == AETHER_LITE_OK);
        CHECK(aether_lite_shutdown(&first.runtime) == AETHER_LITE_OK);
        CHECK(aether_lite_feed(&first.runtime, frame, length, length, 1).status ==
              AETHER_LITE_STOPPED);
        CHECK(aether_lite_register(&first.runtime, 45, handle, &first.handler) ==
              AETHER_LITE_STOPPED);
        CHECK(aether_lite_tx_view(&first.runtime).size == queued && first.handler.calls == calls);
        CHECK(aether_lite_tx_consume(&first.runtime, 1) == AETHER_LITE_OK);
        drain(&first.runtime);
    }
    {
        fixture invalid = {0};
        aether_lite_config config = configuration(&invalid);
        CHECK(aether_lite_feed(&invalid.runtime, NULL, 0, 0, 0).status ==
              AETHER_LITE_INVALID_ARGUMENT);
        CHECK(aether_lite_init(NULL, config) == AETHER_LITE_INVALID_ARGUMENT);
        config.response_capacity = 3;
        CHECK(aether_lite_init(&invalid.runtime, config) == AETHER_LITE_INVALID_ARGUMENT);
        config = configuration(&invalid);
        config.tx_capacity = 67;
        CHECK(aether_lite_init(&invalid.runtime, config) == AETHER_LITE_INVALID_ARGUMENT);
        config = configuration(&invalid);
        config.rx_storage = config.tx_storage;
        CHECK(aether_lite_init(&invalid.runtime, config) == AETHER_LITE_INVALID_ARGUMENT);
        config = configuration(&invalid);
        config.generation = 0;
        CHECK(aether_lite_init(&invalid.runtime, config) == AETHER_LITE_INVALID_ARGUMENT);
        config = configuration(&invalid);
        config.max_payload = 3;
        CHECK(aether_lite_init(&invalid.runtime, config) == AETHER_LITE_INVALID_ARGUMENT);
    }
    CHECK(aether_lite_feed(&second.runtime, second.tx, sizeof(second.tx), 1, 1).status ==
          AETHER_LITE_INVALID_ARGUMENT);
    CHECK(aether_lite_feed(&second.runtime, NULL, 1, 1, 1).status == AETHER_LITE_INVALID_ARGUMENT);
    printf("C99 service checks passed; context=%zu bytes; two independent contexts\n",
           sizeof(aether_lite_context));
    return 0;
}

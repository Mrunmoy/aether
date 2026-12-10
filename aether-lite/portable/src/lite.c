/* SPDX-License-Identifier: MIT */
#include "aether/lite.h"

static int overlaps(const void* first, size_t first_size, const void* second, size_t second_size)
{
    uintptr_t a;
    uintptr_t b;
    if (first_size == 0 || second_size == 0)
    {
        return 0;
    }
    a = (uintptr_t)first;
    b = (uintptr_t)second;
    return a >= b ? a - b < second_size : b - a < first_size;
}

static size_t registration_bytes(aether_lite_config config)
{
    return config.registration_capacity * sizeof(aether_lite_registration);
}

static int storage_disjoint(const aether_lite_context* context, aether_lite_config config)
{
    const void* locations[5];
    size_t sizes[5];
    size_t i;
    size_t j;
    locations[0] = context;
    locations[1] = config.registrations;
    locations[2] = config.rx_storage;
    locations[3] = config.tx_storage;
    locations[4] = config.response_storage;
    sizes[0] = sizeof(*context);
    sizes[1] = registration_bytes(config);
    sizes[2] = config.rx_capacity;
    sizes[3] = config.tx_capacity;
    sizes[4] = config.response_capacity;
    for (i = 0; i < 5; ++i)
    {
        for (j = i + 1; j < 5; ++j)
        {
            if (overlaps(locations[i], sizes[i], locations[j], sizes[j]))
            {
                return 0;
            }
        }
    }
    return 1;
}

static int input_disjoint(const aether_lite_context* context, const uint8_t* input, size_t size)
{
    const aether_lite_config* config = &context->config;
    return !overlaps(input, size, context, sizeof(*context)) &&
           !overlaps(input, size, config->registrations, registration_bytes(*config)) &&
           !overlaps(input, size, config->rx_storage, config->rx_capacity) &&
           !overlaps(input, size, config->tx_storage, config->tx_capacity) &&
           !overlaps(input, size, config->response_storage, config->response_capacity);
}

aether_lite_status aether_lite_init(aether_lite_context* context, aether_lite_config config)
{
    uint64_t maximum = config.max_payload;
    size_t required;
    size_t i;
    if (context == NULL)
    {
        return AETHER_LITE_INVALID_ARGUMENT;
    }
    /* Configuration is passed by value so clearing the context cannot erase it. */
    *context = (aether_lite_context){0};
    if (config.generation == 0 || maximum < AETHER_LITE_RESPONSE_PREFIX ||
        maximum > SIZE_MAX - AETHER_WIRE_OVERHEAD ||
        config.registration_capacity > SIZE_MAX / sizeof(aether_lite_registration) ||
        (config.registration_capacity != 0 && config.registrations == NULL) ||
        config.rx_storage == NULL || config.tx_storage == NULL || config.response_storage == NULL ||
        config.response_capacity < AETHER_LITE_RESPONSE_PREFIX)
    {
        return AETHER_LITE_INVALID_ARGUMENT;
    }
    required = AETHER_WIRE_OVERHEAD + (size_t)maximum;
    if (config.rx_capacity < required || config.tx_capacity < required ||
        !storage_disjoint(context, config))
    {
        return AETHER_LITE_INVALID_ARGUMENT;
    }
    if (aether_stream_init(&context->rx, config.rx_storage, config.rx_capacity,
                           config.max_payload) != AETHER_STREAM_PROGRESS)
    {
        return AETHER_LITE_INVALID_ARGUMENT;
    }
    for (i = 0; i < config.registration_capacity; ++i)
    {
        config.registrations[i] = (aether_lite_registration){0};
    }
    context->config = config;
    context->valid = 1;
    return AETHER_LITE_OK;
}

aether_lite_status aether_lite_register(aether_lite_context* context, uint32_t contract_id,
                                        aether_lite_handler handler, void* handler_context)
{
    size_t i;
    if (context == NULL || context->valid != 1 || handler == NULL)
    {
        return AETHER_LITE_INVALID_ARGUMENT;
    }
    if (context->stopped)
    {
        return AETHER_LITE_STOPPED;
    }
    for (i = 0; i < context->registration_count; ++i)
    {
        if (context->config.registrations[i].contract_id == contract_id)
        {
            return AETHER_LITE_DUPLICATE_CONTRACT;
        }
    }
    if (context->registration_count == context->config.registration_capacity)
    {
        return AETHER_LITE_FULL;
    }
    context->config.registrations[context->registration_count] =
        (aether_lite_registration){contract_id, handler, handler_context};
    ++context->registration_count;
    return AETHER_LITE_OK;
}

static aether_lite_status dispatch(aether_lite_context* context, aether_wire_decode_result frame)
{
    aether_lite_registration* registration = NULL;
    uint32_t remote_status = 0;
    size_t response_size = 0;
    size_t response_capacity;
    size_t i;
    aether_wire_metadata response;
    aether_wire_encode_result encoded;
    if (frame.metadata.generation != context->config.generation)
    {
        return AETHER_LITE_STALE_GENERATION;
    }
    if ((frame.metadata.kind != AETHER_WIRE_REQUEST &&
         frame.metadata.kind != AETHER_WIRE_NOTIFICATION) ||
        (frame.metadata.kind == AETHER_WIRE_REQUEST && frame.metadata.correlation == 0) ||
        (frame.metadata.kind == AETHER_WIRE_NOTIFICATION && frame.metadata.correlation != 0))
    {
        return AETHER_LITE_MALFORMED;
    }
    for (i = 0; i < context->registration_count; ++i)
    {
        if (context->config.registrations[i].contract_id == frame.metadata.contract_id)
        {
            registration = &context->config.registrations[i];
            break;
        }
    }
    if (frame.metadata.kind == AETHER_WIRE_NOTIFICATION)
    {
        if (registration == NULL)
        {
            return AETHER_LITE_UNKNOWN_CONTRACT;
        }
        remote_status =
            registration->handler(registration->context, frame.metadata.kind, frame.payload,
                                  frame.payload_size, NULL, 0, &response_size);
        return remote_status <= AETHER_LITE_APPLICATION_STATUS_MAX && response_size == 0
                   ? AETHER_LITE_OK
                   : AETHER_LITE_HANDLER_FAILURE;
    }
    response_capacity = context->config.response_capacity;
    if (response_capacity > context->config.max_payload)
    {
        response_capacity = context->config.max_payload;
    }
    response_capacity -= AETHER_LITE_RESPONSE_PREFIX;
    if (registration == NULL)
    {
        remote_status = AETHER_LITE_REMOTE_UNKNOWN_CONTRACT;
    }
    else
    {
        remote_status = registration->handler(
            registration->context, frame.metadata.kind, frame.payload, frame.payload_size,
            context->config.response_storage + AETHER_LITE_RESPONSE_PREFIX, response_capacity,
            &response_size);
        if (response_size > response_capacity || remote_status > AETHER_LITE_APPLICATION_STATUS_MAX)
        {
            response_size = 0;
            remote_status = AETHER_LITE_REMOTE_HANDLER_FAILURE;
        }
    }
    for (i = 0; i < AETHER_LITE_RESPONSE_PREFIX; ++i)
    {
        context->config.response_storage[i] = (uint8_t)(remote_status >> (i * 8));
    }
    response = frame.metadata;
    response.kind = AETHER_WIRE_RESPONSE;
    encoded = aether_wire_encode(
        response, context->config.response_storage, AETHER_LITE_RESPONSE_PREFIX + response_size,
        context->config.tx_storage, context->config.tx_capacity, context->config.max_payload);
    if (encoded.status != AETHER_WIRE_OK)
    {
        return AETHER_LITE_HANDLER_FAILURE;
    }
    context->tx_size = encoded.size;
    context->tx_offset = 0;
    return AETHER_LITE_BACKPRESSURE;
}

static size_t add_saturated(size_t first, size_t second)
{
    return second > SIZE_MAX - first ? SIZE_MAX : first + second;
}

aether_lite_feed_result aether_lite_feed(aether_lite_context* context, const uint8_t* input,
                                         size_t input_size, size_t byte_budget, size_t frame_budget)
{
    aether_lite_feed_result result = {AETHER_LITE_OK, 0, 0, 0};
    size_t limit = input_size < byte_budget ? input_size : byte_budget;
    if (context == NULL || context->valid != 1 || (input_size != 0 && input == NULL) ||
        !input_disjoint(context, input, input_size))
    {
        result.status = AETHER_LITE_INVALID_ARGUMENT;
        return result;
    }
    if (context->stopped)
    {
        result.status = AETHER_LITE_STOPPED;
        return result;
    }
    if (context->tx_size != context->tx_offset)
    {
        result.status = AETHER_LITE_BACKPRESSURE;
        return result;
    }
    while (result.frames < frame_budget)
    {
        const uint8_t* remaining = input != NULL ? input + result.consumed : NULL;
        aether_stream_result parsed = aether_stream_feed(
            &context->rx, remaining, input_size - result.consumed, limit - result.consumed);
        result.consumed += parsed.consumed;
        result.rejected = add_saturated(result.rejected, parsed.rejected);
        if (parsed.status == AETHER_STREAM_INVALID_ARGUMENT)
        {
            result.status = AETHER_LITE_INVALID_ARGUMENT;
            return result;
        }
        if (parsed.status != AETHER_STREAM_FRAME_READY)
        {
            return result;
        }
        ++result.frames;
        result.status = dispatch(context, parsed.frame);
        if (aether_stream_consume(&context->rx) != AETHER_STREAM_PROGRESS)
        {
            result.status = AETHER_LITE_HANDLER_FAILURE;
            return result;
        }
        if (result.status != AETHER_LITE_OK)
        {
            if (result.status != AETHER_LITE_BACKPRESSURE)
            {
                result.rejected = add_saturated(result.rejected, 1);
            }
            return result;
        }
    }
    return result;
}

aether_lite_tx_result aether_lite_tx_view(const aether_lite_context* context)
{
    aether_lite_tx_result result = {AETHER_LITE_OK, NULL, 0};
    if (context == NULL || context->valid != 1)
    {
        result.status = AETHER_LITE_INVALID_ARGUMENT;
        return result;
    }
    result.size = context->tx_size - context->tx_offset;
    if (result.size != 0)
    {
        result.data = context->config.tx_storage + context->tx_offset;
    }
    return result;
}

aether_lite_status aether_lite_tx_consume(aether_lite_context* context, size_t count)
{
    if (context == NULL || context->valid != 1 || count > context->tx_size - context->tx_offset)
    {
        return AETHER_LITE_INVALID_ARGUMENT;
    }
    context->tx_offset += count;
    if (context->tx_offset == context->tx_size)
    {
        context->tx_offset = 0;
        context->tx_size = 0;
    }
    return AETHER_LITE_OK;
}

aether_lite_status aether_lite_reset_rx(aether_lite_context* context)
{
    if (context == NULL || context->valid != 1)
    {
        return AETHER_LITE_INVALID_ARGUMENT;
    }
    return aether_stream_reset(&context->rx) == AETHER_STREAM_PROGRESS
               ? AETHER_LITE_OK
               : AETHER_LITE_HANDLER_FAILURE;
}

aether_lite_status aether_lite_shutdown(aether_lite_context* context)
{
    aether_lite_status status = aether_lite_reset_rx(context);
    if (status != AETHER_LITE_OK)
    {
        return status;
    }
    context->stopped = 1;
    return AETHER_LITE_OK;
}

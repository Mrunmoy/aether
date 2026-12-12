#include "echo_core.h"

#include <string.h>
static int echo_put(uint8_t* output, size_t* pos, uint64_t value, size_t width)
{
    size_t i;
    if (width > 64u - *pos)
        return 0;
    for (i = 0; i < width; ++i)
    {
        output[(*pos)++] = (uint8_t)value;
        value >>= 8;
    }
    return 1;
}
static int echo_get(const uint8_t* input, size_t size, size_t* pos, uint64_t* value, size_t width)
{
    size_t i;
    if (width > size - *pos)
        return 0;
    *value = 0;
    for (i = 0; i < width; ++i)
        *value |= (uint64_t)input[(*pos)++] << (8u * i);
    return 1;
}
static echo_codec echo_write_copy_request(uint8_t* output, size_t* pos,
                                          const echo_copy_request* value)
{
    if (!echo_put(output, pos, 3, 2) || !echo_put(output, pos, 1u, 4))
        return ECHO_CAPACITY;
    {
        if (value->data.size > 8u)
            return ECHO_VALUE;
        if (!echo_put(output, pos, value->data.size, 2))
            return ECHO_CAPACITY;
        for (size_t i1 = 0; i1 < value->data.size; ++i1)
        {
            if (!echo_put(output, pos, (uint64_t)value->data.values[i1], 1))
                return ECHO_CAPACITY;
        }
    }
    return ECHO_OK;
}
static echo_codec echo_read_copy_request(const uint8_t* input, size_t size, size_t* pos,
                                         echo_copy_request* value)
{
    uint64_t version, identity;
    if (!echo_get(input, size, pos, &version, 2) || !echo_get(input, size, pos, &identity, 4))
        return ECHO_MALFORMED;
    if (version != 3u)
        return ECHO_VERSION;
    if (identity != 1u)
        return ECHO_IDENTITY;
    {
        uint64_t count2;
        if (!echo_get(input, size, pos, &count2, 2))
            return ECHO_MALFORMED;
        if (count2 > 8u)
            return ECHO_VALUE;
        value->data.size = (uint16_t)count2;
        for (size_t i2 = 0; i2 < value->data.size; ++i2)
        {
            uint64_t raw2;
            if (!echo_get(input, size, pos, &raw2, 1))
                return ECHO_MALFORMED;
            value->data.values[i2] = (uint8_t)raw2;
        }
    }
    return ECHO_OK;
}
echo_codec echo_encode_copy_request(const echo_copy_request* value, uint8_t* output,
                                    size_t capacity, size_t* size)
{
    uint8_t scratch[64];
    size_t pos = 0;
    echo_codec status;
    if (value == NULL || size == NULL || (capacity != 0 && output == NULL))
        return ECHO_INVALID;
    status = echo_write_copy_request(scratch, &pos, value);
    if (status != ECHO_OK)
        return status;
    if (capacity < pos)
        return ECHO_CAPACITY;
    memcpy(output, scratch, pos);
    *size = pos;
    return ECHO_OK;
}
echo_codec echo_decode_copy_request(const uint8_t* input, size_t size, echo_copy_request* value)
{
    echo_copy_request temporary = {0};
    size_t pos = 0;
    echo_codec status;
    if (value == NULL || input == NULL)
        return ECHO_INVALID;
    if (size < 8u || size > 16u)
        return ECHO_MALFORMED;
    status = echo_read_copy_request(input, size, &pos, &temporary);
    if (status != ECHO_OK)
        return status;
    if (pos != size)
        return ECHO_MALFORMED;
    memcpy(value, &temporary, sizeof(temporary));
    return ECHO_OK;
}
static echo_codec echo_write_copy_response(uint8_t* output, size_t* pos,
                                           const echo_copy_response* value)
{
    if (!echo_put(output, pos, 3, 2) || !echo_put(output, pos, 1u, 4))
        return ECHO_CAPACITY;
    {
        if (value->result.size > 8u)
            return ECHO_VALUE;
        if (!echo_put(output, pos, value->result.size, 2))
            return ECHO_CAPACITY;
        for (size_t i3 = 0; i3 < value->result.size; ++i3)
        {
            if (!echo_put(output, pos, (uint64_t)value->result.values[i3], 1))
                return ECHO_CAPACITY;
        }
    }
    return ECHO_OK;
}
static echo_codec echo_read_copy_response(const uint8_t* input, size_t size, size_t* pos,
                                          echo_copy_response* value)
{
    uint64_t version, identity;
    if (!echo_get(input, size, pos, &version, 2) || !echo_get(input, size, pos, &identity, 4))
        return ECHO_MALFORMED;
    if (version != 3u)
        return ECHO_VERSION;
    if (identity != 1u)
        return ECHO_IDENTITY;
    {
        uint64_t count4;
        if (!echo_get(input, size, pos, &count4, 2))
            return ECHO_MALFORMED;
        if (count4 > 8u)
            return ECHO_VALUE;
        value->result.size = (uint16_t)count4;
        for (size_t i4 = 0; i4 < value->result.size; ++i4)
        {
            uint64_t raw4;
            if (!echo_get(input, size, pos, &raw4, 1))
                return ECHO_MALFORMED;
            value->result.values[i4] = (uint8_t)raw4;
        }
    }
    return ECHO_OK;
}
echo_codec echo_encode_copy_response(const echo_copy_response* value, uint8_t* output,
                                     size_t capacity, size_t* size)
{
    uint8_t scratch[64];
    size_t pos = 0;
    echo_codec status;
    if (value == NULL || size == NULL || (capacity != 0 && output == NULL))
        return ECHO_INVALID;
    status = echo_write_copy_response(scratch, &pos, value);
    if (status != ECHO_OK)
        return status;
    if (capacity < pos)
        return ECHO_CAPACITY;
    memcpy(output, scratch, pos);
    *size = pos;
    return ECHO_OK;
}
echo_codec echo_decode_copy_response(const uint8_t* input, size_t size, echo_copy_response* value)
{
    echo_copy_response temporary = {0};
    size_t pos = 0;
    echo_codec status;
    if (value == NULL || input == NULL)
        return ECHO_INVALID;
    if (size < 8u || size > 16u)
        return ECHO_MALFORMED;
    status = echo_read_copy_response(input, size, &pos, &temporary);
    if (status != ECHO_OK)
        return status;
    if (pos != size)
        return ECHO_MALFORMED;
    memcpy(value, &temporary, sizeof(temporary));
    return ECHO_OK;
}
static echo_codec echo_write_note_notification(uint8_t* output, size_t* pos,
                                               const echo_note_notification* value)
{
    if (!echo_put(output, pos, 3, 2) || !echo_put(output, pos, 9u, 4))
        return ECHO_CAPACITY;
    {
        if (!echo_put(output, pos, (uint64_t)value->value, 4))
            return ECHO_CAPACITY;
    }
    return ECHO_OK;
}
static echo_codec echo_read_note_notification(const uint8_t* input, size_t size, size_t* pos,
                                              echo_note_notification* value)
{
    uint64_t version, identity;
    if (!echo_get(input, size, pos, &version, 2) || !echo_get(input, size, pos, &identity, 4))
        return ECHO_MALFORMED;
    if (version != 3u)
        return ECHO_VERSION;
    if (identity != 9u)
        return ECHO_IDENTITY;
    {
        uint64_t raw6;
        if (!echo_get(input, size, pos, &raw6, 4))
            return ECHO_MALFORMED;
        value->value = (uint32_t)raw6;
    }
    return ECHO_OK;
}
echo_codec echo_encode_note_notification(const echo_note_notification* value, uint8_t* output,
                                         size_t capacity, size_t* size)
{
    uint8_t scratch[64];
    size_t pos = 0;
    echo_codec status;
    if (value == NULL || size == NULL || (capacity != 0 && output == NULL))
        return ECHO_INVALID;
    status = echo_write_note_notification(scratch, &pos, value);
    if (status != ECHO_OK)
        return status;
    if (capacity < pos)
        return ECHO_CAPACITY;
    memcpy(output, scratch, pos);
    *size = pos;
    return ECHO_OK;
}
echo_codec echo_decode_note_notification(const uint8_t* input, size_t size,
                                         echo_note_notification* value)
{
    echo_note_notification temporary = {0};
    size_t pos = 0;
    echo_codec status;
    if (value == NULL || input == NULL)
        return ECHO_INVALID;
    if (size < 10u || size > 10u)
        return ECHO_MALFORMED;
    status = echo_read_note_notification(input, size, &pos, &temporary);
    if (status != ECHO_OK)
        return status;
    if (pos != size)
        return ECHO_MALFORMED;
    memcpy(value, &temporary, sizeof(temporary));
    return ECHO_OK;
}
static uint32_t echo_dispatch(void* context, aether_wire_kind kind, const uint8_t* request,
                              size_t request_size, uint8_t* response, size_t capacity,
                              size_t* response_size)
{
    echo_handlers* handlers = (echo_handlers*)context;
    uint64_t method = 0;
    size_t pos = 2;
    (void)handlers;
    (void)response;
    (void)capacity;
    *response_size = 0;
    if (kind != AETHER_WIRE_REQUEST || request_size < 6 ||
        !echo_get(request, request_size, &pos, &method, 4))
        return UINT32_MAX;
    switch (method)
    {
        case 1u:
        {
            echo_copy_request decoded;
            echo_copy_response prepared = {0};
            uint32_t status;
            if (handlers->copy == NULL || capacity < 16u ||
                echo_decode_copy_request(request, request_size, &decoded) != ECHO_OK)
                return UINT32_MAX;
            status = handlers->copy(handlers->context, &decoded, &prepared);
            if (status > AETHER_LITE_APPLICATION_STATUS_MAX ||
                echo_encode_copy_response(&prepared, response, capacity, response_size) != ECHO_OK)
                return UINT32_MAX;
            return status;
        }
        default: return UINT32_MAX;
    }
}
aether_lite_status echo_register_service(aether_lite_context* runtime, echo_handlers* handlers)
{
    if (handlers == NULL)
        return AETHER_LITE_INVALID_ARGUMENT;
    return aether_lite_register(runtime, 42u, echo_dispatch, handlers);
}
static uint32_t echo_dispatch_note(void* context, aether_wire_kind kind, const uint8_t* request,
                                   size_t request_size, uint8_t* response, size_t capacity,
                                   size_t* response_size)
{
    echo_handlers* handlers = (echo_handlers*)context;
    echo_note_notification decoded;
    (void)response;
    (void)capacity;
    *response_size = 0;
    if (kind != AETHER_WIRE_NOTIFICATION || handlers->note == NULL ||
        echo_decode_note_notification(request, request_size, &decoded) != ECHO_OK)
        return UINT32_MAX;
    handlers->note(handlers->context, &decoded);
    return 0;
}
aether_lite_status echo_register_note(aether_lite_context* runtime, echo_handlers* handlers)
{
    if (handlers == NULL)
        return AETHER_LITE_INVALID_ARGUMENT;
    return aether_lite_register(runtime, 9u, echo_dispatch_note, handlers);
}
aether_lite_status echo_send_note(aether_lite_context* runtime, const echo_note_notification* value)
{
    uint8_t payload[64];
    size_t size = 0;
    if (echo_encode_note_notification(value, payload, sizeof(payload), &size) != ECHO_OK)
        return AETHER_LITE_INVALID_ARGUMENT;
    return aether_lite_send_notification(runtime, 9u, payload, size);
}

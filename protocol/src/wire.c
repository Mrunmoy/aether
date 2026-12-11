/* SPDX-License-Identifier: MIT */
#include "aether/wire.h"

#include "internal.h"

static const uint8_t k_magic[4] = {'A', 'T', 'H', 'R'};

static int valid_kind(aether_wire_kind kind)
{
    return kind >= AETHER_WIRE_MESSAGE && kind <= AETHER_WIRE_CANCELLATION;
}

static void put(uint8_t* output, size_t offset, uint64_t value, size_t width)
{
    size_t i;
    for (i = 0; i < width; ++i)
    {
        output[offset + i] = (uint8_t)(value & UINT64_C(255));
        value >>= 8;
    }
}

static uint64_t get(const uint8_t* input, size_t offset, size_t width)
{
    size_t i;
    uint64_t value = 0;
    for (i = 0; i < width; ++i)
    {
        value |= (uint64_t)input[offset + i] << (8 * i);
    }
    return value;
}

static uint32_t crc32(const uint8_t* bytes, size_t count)
{
    size_t i;
    uint32_t value = UINT32_C(0xffffffff);
    for (i = 0; i < count; ++i)
    {
        unsigned bit;
        value ^= bytes[i];
        for (bit = 0; bit < 8; ++bit)
        {
            value = (value >> 1) ^ ((value & 1u) != 0u ? UINT32_C(0xedb88320) : 0u);
        }
    }
    return value ^ UINT32_C(0xffffffff);
}

static aether_wire_encode_result encode_failure(aether_wire_status status)
{
    aether_wire_encode_result result = {status, 0};
    return result;
}
static aether_wire_decode_result decode_failure(aether_wire_status status)
{
    aether_wire_decode_result result = {0};
    result.status = status;
    return result;
}

aether_wire_encode_result aether_wire_encode(aether_wire_metadata metadata, const uint8_t* payload,
                                             size_t payload_size, uint8_t* output,
                                             size_t output_capacity, uint32_t max_payload)
{
    size_t size;
    size_t i;
    aether_wire_encode_result result;
    if (!valid_kind(metadata.kind) || metadata.generation == 0 ||
        (payload_size != 0 && payload == NULL) || (output_capacity != 0 && output == NULL) ||
        aether_spans_overlap(payload, payload_size, output, output_capacity))
    {
        return encode_failure(AETHER_WIRE_INVALID_ARGUMENT);
    }
    if (payload_size > max_payload || payload_size > SIZE_MAX - AETHER_WIRE_OVERHEAD)
    {
        return encode_failure(AETHER_WIRE_PAYLOAD_LIMIT);
    }
    size = AETHER_WIRE_OVERHEAD + payload_size;
    if (output_capacity < size)
    {
        return encode_failure(AETHER_WIRE_INSUFFICIENT_CAPACITY);
    }
    for (i = 0; i < 4; ++i)
    {
        output[i] = k_magic[i];
    }
    output[4] = AETHER_WIRE_VERSION;
    output[5] = (uint8_t)metadata.kind;
    output[6] = 0;
    output[7] = 0;
    put(output, 8, metadata.generation, 8);
    put(output, 16, metadata.correlation, 8);
    put(output, 24, metadata.contract_id, 4);
    put(output, 28, (uint64_t)payload_size, 4);
    for (i = 0; i < payload_size; ++i)
    {
        output[AETHER_WIRE_HEADER_SIZE + i] = payload[i];
    }
    put(output, size - 4, crc32(output, size - 4), 4);
    result.status = AETHER_WIRE_OK;
    result.size = size;
    return result;
}

aether_wire_decode_result aether_wire_decode(const uint8_t* input, size_t input_size,
                                             uint32_t max_payload)
{
    size_t i;
    size_t size;
    uint64_t length;
    uint64_t generation;
    aether_wire_kind kind;
    aether_wire_decode_result result;
    if (input_size != 0 && input == NULL)
    {
        return decode_failure(AETHER_WIRE_INVALID_ARGUMENT);
    }
    if (input_size < AETHER_WIRE_HEADER_SIZE)
    {
        return decode_failure(AETHER_WIRE_INCOMPLETE);
    }
    for (i = 0; i < 4; ++i)
    {
        if (input[i] != k_magic[i])
        {
            return decode_failure(AETHER_WIRE_MALFORMED);
        }
    }
    if (input[4] != AETHER_WIRE_VERSION)
    {
        return decode_failure(AETHER_WIRE_UNSUPPORTED_VERSION);
    }
    kind = (aether_wire_kind)input[5];
    generation = get(input, 8, 8);
    if (!valid_kind(kind) || input[6] != 0 || input[7] != 0 || generation == 0)
    {
        return decode_failure(AETHER_WIRE_MALFORMED);
    }
    length = get(input, 28, 4);
    if (length > max_payload || length > SIZE_MAX - AETHER_WIRE_OVERHEAD)
    {
        return decode_failure(AETHER_WIRE_PAYLOAD_LIMIT);
    }
    size = AETHER_WIRE_OVERHEAD + (size_t)length;
    if (input_size < size)
    {
        return decode_failure(AETHER_WIRE_INCOMPLETE);
    }
    if (get(input, size - 4, 4) != crc32(input, size - 4))
    {
        return decode_failure(AETHER_WIRE_INTEGRITY_FAILURE);
    }
    result.status = AETHER_WIRE_OK;
    result.metadata.kind = kind;
    result.metadata.generation = generation;
    result.metadata.correlation = get(input, 16, 8);
    result.metadata.contract_id = (uint32_t)get(input, 24, 4);
    result.payload = input + AETHER_WIRE_HEADER_SIZE;
    result.payload_size = (size_t)length;
    result.consumed = size;
    return result;
}

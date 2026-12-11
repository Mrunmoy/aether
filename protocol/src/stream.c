/* SPDX-License-Identifier: MIT */
#include "aether/stream.h"

#include "internal.h"

static const uint8_t k_magic[4] = {'A', 'T', 'H', 'R'};

static aether_wire_decode_result no_frame(void)
{
    aether_wire_decode_result result = {0};
    result.status = AETHER_WIRE_INCOMPLETE;
    return result;
}

static aether_stream_result stream_result(aether_stream_status status)
{
    aether_stream_result result = {0};
    result.status = status;
    result.frame = no_frame();
    return result;
}

aether_stream_status aether_stream_init(aether_stream* state, uint8_t* storage, size_t capacity,
                                        uint32_t max_payload)
{
    size_t required;
    uint64_t length = max_payload;
    int overlap;
    if (state == NULL)
    {
        return AETHER_STREAM_INVALID_ARGUMENT;
    }
    overlap = aether_spans_overlap(state, sizeof(*state), storage, capacity);
    *state = (aether_stream){0};
    state->ready = no_frame();
    if (overlap || length > SIZE_MAX - AETHER_WIRE_OVERHEAD || storage == NULL)
    {
        return AETHER_STREAM_INVALID_ARGUMENT;
    }
    required = AETHER_WIRE_OVERHEAD + (size_t)length;
    if (capacity < required)
    {
        return AETHER_STREAM_INVALID_ARGUMENT;
    }
    state->storage = storage;
    state->capacity = required;
    state->max_payload = max_payload;
    state->valid = 1;
    return AETHER_STREAM_PROGRESS;
}

static int prefix_matches(const aether_stream* state, size_t offset)
{
    size_t i;
    size_t remaining = state->size - offset;
    size_t count = remaining < 4 ? remaining : 4;
    for (i = 0; i < count; ++i)
    {
        if (state->storage[offset + i] != k_magic[i])
        {
            return 0;
        }
    }
    return 1;
}

static void discard_prefix(aether_stream* state, size_t count)
{
    size_t i;
    size_t remaining = state->size - count;
    for (i = 0; i < remaining; ++i)
    {
        state->storage[i] = state->storage[count + i];
    }
    state->size = remaining;
}

static void resynchronize(aether_stream* state, size_t start)
{
    size_t offset;
    for (offset = start; offset < state->size; ++offset)
    {
        if (prefix_matches(state, offset))
        {
            discard_prefix(state, offset);
            return;
        }
    }
    state->size = 0;
}

aether_stream_result aether_stream_feed(aether_stream* state, const uint8_t* input,
                                        size_t input_size, size_t byte_budget)
{
    size_t limit;
    aether_stream_result result;
    if (state == NULL || state->valid != 1 || (input_size != 0 && input == NULL) ||
        aether_spans_overlap(input, input_size, state->storage, state->capacity) ||
        aether_spans_overlap(input, input_size, state, sizeof(*state)))
    {
        return stream_result(AETHER_STREAM_INVALID_ARGUMENT);
    }
    result = stream_result(AETHER_STREAM_PROGRESS);
    if (state->ready.status == AETHER_WIRE_OK)
    {
        result.status = AETHER_STREAM_FRAME_READY;
        result.frame = state->ready;
        return result;
    }
    limit = input_size < byte_budget ? input_size : byte_budget;
    for (;;)
    {
        if (state->size != 0 && !prefix_matches(state, 0))
        {
            resynchronize(state, 1);
        }
        if (state->size >= AETHER_WIRE_HEADER_SIZE)
        {
            aether_wire_decode_result decoded =
                aether_wire_decode(state->storage, state->size, state->max_payload);
            if (decoded.status == AETHER_WIRE_OK)
            {
                state->ready = decoded;
                result.status = AETHER_STREAM_FRAME_READY;
                result.frame = decoded;
                return result;
            }
            if (decoded.status != AETHER_WIRE_INCOMPLETE)
            {
                /* Every rejection removes at least one byte; no recursive scan. */
                if (result.rejected != SIZE_MAX)
                {
                    ++result.rejected;
                }
                resynchronize(state, 1);
                continue;
            }
        }
        if (result.consumed == limit)
        {
            return result;
        }
        if (state->size == state->capacity)
        {
            resynchronize(state, 1);
            continue;
        }
        state->storage[state->size] = input[result.consumed];
        ++state->size;
        ++result.consumed;
    }
}

aether_stream_status aether_stream_consume(aether_stream* state)
{
    size_t consumed;
    if (state == NULL || state->valid != 1)
    {
        return AETHER_STREAM_INVALID_ARGUMENT;
    }
    if (state->ready.status != AETHER_WIRE_OK)
    {
        return AETHER_STREAM_NO_FRAME;
    }
    consumed = state->ready.consumed;
    state->ready = no_frame();
    discard_prefix(state, consumed);
    return AETHER_STREAM_PROGRESS;
}

aether_stream_status aether_stream_reset(aether_stream* state)
{
    if (state == NULL || state->valid != 1)
    {
        return AETHER_STREAM_INVALID_ARGUMENT;
    }
    state->ready = no_frame();
    state->size = 0;
    return AETHER_STREAM_PROGRESS;
}

size_t aether_stream_buffered(const aether_stream* state)
{
    return state != NULL && state->valid == 1 ? state->size : 0;
}

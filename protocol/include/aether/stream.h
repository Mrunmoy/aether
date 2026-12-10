/* SPDX-License-Identifier: MIT */
#ifndef AETHER_STREAM_H
#define AETHER_STREAM_H
#include "aether/wire.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum aether_stream_status
    {
        AETHER_STREAM_PROGRESS = 0,
        AETHER_STREAM_FRAME_READY = 1,
        AETHER_STREAM_INVALID_ARGUMENT = 2,
        AETHER_STREAM_NO_FRAME = 3
    } aether_stream_status;

    typedef struct aether_stream_result
    {
        aether_stream_status status;
        size_t consumed;
        size_t rejected;
        aether_wire_decode_result frame;
    } aether_stream_result;

    /* Caller-owned local state, not a serialized structure. Fields are implementation
     * state: do not inspect, copy, move or alter after initialization. Storage is
     * exclusive to this context. All calls require external serialization. */
    typedef struct aether_stream
    {
        uint8_t* storage;
        size_t capacity;
        size_t size;
        uint32_t max_payload;
        int valid;
        aether_wire_decode_result ready;
    } aether_stream;

    /* Always initializes nonnull state, even on rejection. Requires disjoint valid
     * context and storage memory. Reinitialization invalidates all previous views. */
    aether_stream_status aether_stream_init(aether_stream* state, uint8_t* storage, size_t capacity,
                                            uint32_t max_payload);

    /* Accepts at most byte_budget bytes. Frame-ready backpressure accepts zero bytes
     * until consume/reset. Input cannot overlap storage or the context itself.
     * A zero budget may process an already buffered suffix. Work is bounded by
     * O((capacity + accepted input bytes) * capacity), without recursion. */
    aether_stream_result aether_stream_feed(aether_stream* state, const uint8_t* input,
                                            size_t input_size, size_t byte_budget);

    aether_stream_status aether_stream_consume(aether_stream* state);
    aether_stream_status aether_stream_reset(aether_stream* state);
    size_t aether_stream_buffered(const aether_stream* state);

#ifdef __cplusplus
}
#endif
#endif

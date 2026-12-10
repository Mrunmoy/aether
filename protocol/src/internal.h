/* SPDX-License-Identifier: MIT */
#ifndef AETHER_PROTOCOL_INTERNAL_H
#define AETHER_PROTOCOL_INTERNAL_H
#include <stddef.h>
#include <stdint.h>

static int aether_spans_overlap(const void* input, size_t input_size, const void* output,
                                size_t output_size)
{
    uintptr_t source;
    uintptr_t destination;
    if (input_size == 0 || output_size == 0)
    {
        return 0;
    }
    source = (uintptr_t)input;
    destination = (uintptr_t)output;
    return source >= destination ? source - destination < output_size
                                 : destination - source < input_size;
}
#endif

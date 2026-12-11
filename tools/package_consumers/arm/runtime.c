/* SPDX-License-Identifier: MIT */
/* Copied from protocol/examples/baremetal/runtime.c.
 * Derived from Aether's freestanding C++ byte-operation fixture, expressed in C99. */
#include <stddef.h>

void* memset(void* destination, int value, size_t count)
{
    unsigned char* bytes = (unsigned char*)destination;
    size_t i;
    for (i = 0; i < count; ++i)
    {
        bytes[i] = (unsigned char)value;
    }
    return destination;
}

void* memcpy(void* destination, const void* source, size_t count)
{
    unsigned char* output = (unsigned char*)destination;
    const unsigned char* input = (const unsigned char*)source;
    size_t i;
    for (i = 0; i < count; ++i)
    {
        output[i] = input[i];
    }
    return destination;
}

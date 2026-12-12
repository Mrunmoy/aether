/* SPDX-License-Identifier: MIT */
#ifndef AETHER_H743_C_CODEC_H
#define AETHER_H743_C_CODEC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif
    int h743_c_reply(const uint8_t* input, size_t length, uint8_t* output, size_t capacity,
                     uint32_t expected);
#ifdef __cplusplus
}
#endif
#endif

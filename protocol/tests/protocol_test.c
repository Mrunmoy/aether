/* SPDX-License-Identifier: MIT */
#include "aether/stream.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int condition, int line)
{
    if (!condition)
    {
        fprintf(stderr, "C protocol check failed at line %d\n", line);
        exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

/* Header bytes assembled directly from the specification; CRC independently
 * computed by Python zlib.crc32 over the first 35 bytes: 0xdd55e4fb. */
static const uint8_t k_golden[39] = {0x41, 0x54, 0x48, 0x52, 0x01, 0x03, 0x00, 0x00, 0x08, 0x07,
                                     0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x18, 0x17, 0x16, 0x15,
                                     0x14, 0x13, 0x12, 0x11, 0x24, 0x23, 0x22, 0x21, 0x03, 0x00,
                                     0x00, 0x00, 0xa1, 0xb2, 0xc3, 0xfb, 0xe4, 0x55, 0xdd};
static const aether_wire_metadata k_metadata = {AETHER_WIRE_REQUEST, UINT64_C(0x0102030405060708),
                                                UINT64_C(0x1112131415161718), UINT32_C(0x21222324)};

static void wire_checks(void)
{
    const uint8_t payload[3] = {0xa1, 0xb2, 0xc3};
    uint8_t output[39];
    uint8_t changed[39];
    size_t i;
    aether_wire_encode_result encoded =
        aether_wire_encode(k_metadata, payload, sizeof(payload), output, sizeof(output), 3);
    aether_wire_decode_result decoded = aether_wire_decode(k_golden, sizeof(k_golden), 3);
    CHECK(encoded.status == AETHER_WIRE_OK && encoded.size == sizeof(k_golden));
    CHECK(memcmp(output, k_golden, sizeof(output)) == 0);
    CHECK(decoded.status == AETHER_WIRE_OK && decoded.consumed == sizeof(k_golden));
    CHECK(decoded.metadata.kind == k_metadata.kind);
    CHECK(decoded.metadata.generation == k_metadata.generation);
    CHECK(decoded.metadata.correlation == k_metadata.correlation);
    CHECK(decoded.metadata.contract_id == k_metadata.contract_id);
    CHECK(decoded.payload == k_golden + AETHER_WIRE_HEADER_SIZE && decoded.payload_size == 3);
    for (i = 0; i < sizeof(k_golden); ++i)
    {
        aether_wire_decode_result truncated = aether_wire_decode(k_golden, i, 3);
        CHECK(truncated.status == AETHER_WIRE_INCOMPLETE);
        CHECK(truncated.payload == NULL && truncated.payload_size == 0 && truncated.consumed == 0);
        CHECK(truncated.metadata.generation == 0 && truncated.metadata.correlation == 0);
        memcpy(changed, k_golden, sizeof(changed));
        changed[i] ^= 0x80;
        CHECK(aether_wire_decode(changed, sizeof(changed), 3).status != AETHER_WIRE_OK);
    }
    memcpy(changed, k_golden, sizeof(changed));
    changed[4] = 2;
    CHECK(aether_wire_decode(changed, sizeof(changed), 3).status ==
          AETHER_WIRE_UNSUPPORTED_VERSION);
    CHECK(aether_wire_decode(k_golden, sizeof(k_golden), 2).status == AETHER_WIRE_PAYLOAD_LIMIT);
    CHECK(aether_wire_decode(NULL, 1, 3).status == AETHER_WIRE_INVALID_ARGUMENT);
    CHECK(aether_wire_decode(NULL, 0, 3).status == AETHER_WIRE_INCOMPLETE);
    CHECK(aether_wire_encode(k_metadata, NULL, 3, output, sizeof(output), 3).status ==
          AETHER_WIRE_INVALID_ARGUMENT);
    CHECK(aether_wire_encode(k_metadata, payload, 3, NULL, sizeof(output), 3).status ==
          AETHER_WIRE_INVALID_ARGUMENT);
    CHECK(aether_wire_encode(k_metadata, payload, 3, output, sizeof(output) - 1, 3).status ==
          AETHER_WIRE_INSUFFICIENT_CAPACITY);
    CHECK(aether_wire_encode(k_metadata, payload, 3, output, sizeof(output), 2).status ==
          AETHER_WIRE_PAYLOAD_LIMIT);
    CHECK(aether_wire_encode(k_metadata, output, 3, output, sizeof(output), 3).status ==
          AETHER_WIRE_INVALID_ARGUMENT);
    CHECK(memcmp(output, k_golden, sizeof(output)) == 0);
    CHECK(aether_wire_encode(k_metadata, NULL, 0, NULL, 0, 0).status ==
          AETHER_WIRE_INSUFFICIENT_CAPACITY);
    {
        uint8_t empty[36];
        aether_wire_metadata boundary = {AETHER_WIRE_MESSAGE, UINT64_MAX, UINT64_MAX, UINT32_MAX};
        unsigned kind;
        for (kind = 1; kind <= 5; ++kind)
        {
            boundary.kind = (aether_wire_kind)kind;
            CHECK(aether_wire_encode(boundary, NULL, 0, empty, sizeof(empty), 0).status ==
                  AETHER_WIRE_OK);
            decoded = aether_wire_decode(empty, sizeof(empty), 0);
            CHECK(decoded.status == AETHER_WIRE_OK && decoded.payload_size == 0);
            CHECK(decoded.metadata.kind == boundary.kind &&
                  decoded.metadata.generation == UINT64_MAX);
            CHECK(decoded.metadata.correlation == UINT64_MAX &&
                  decoded.metadata.contract_id == UINT32_MAX);
        }
        boundary.kind = (aether_wire_kind)0;
        CHECK(aether_wire_encode(boundary, NULL, 0, empty, sizeof(empty), 0).status ==
              AETHER_WIRE_INVALID_ARGUMENT);
        boundary = k_metadata;
        boundary.generation = 0;
        CHECK(aether_wire_encode(boundary, NULL, 0, empty, sizeof(empty), 0).status ==
              AETHER_WIRE_INVALID_ARGUMENT);
    }
}

static void stream_checks(void)
{
    size_t split;
    uint8_t storage[164];
    aether_stream parser;
    aether_stream_result result;
    CHECK(aether_stream_init(NULL, storage, sizeof(storage), 128) ==
          AETHER_STREAM_INVALID_ARGUMENT);
    CHECK(aether_stream_init(&parser, NULL, 0, 0) == AETHER_STREAM_INVALID_ARGUMENT);
    CHECK(aether_stream_feed(&parser, NULL, 0, 0).status == AETHER_STREAM_INVALID_ARGUMENT);
    CHECK(aether_stream_reset(&parser) == AETHER_STREAM_INVALID_ARGUMENT);
    CHECK(aether_stream_consume(&parser) == AETHER_STREAM_INVALID_ARGUMENT);
    CHECK(aether_stream_buffered(NULL) == 0);
    CHECK(aether_stream_init(&parser, storage, 35, 0) == AETHER_STREAM_INVALID_ARGUMENT);
    for (split = 0; split <= sizeof(k_golden); ++split)
    {
        CHECK(aether_stream_init(&parser, storage, sizeof(storage), 128) == AETHER_STREAM_PROGRESS);
        CHECK(aether_stream_consume(&parser) == AETHER_STREAM_NO_FRAME);
        result = aether_stream_feed(&parser, k_golden, split, split);
        CHECK(result.consumed == split);
        result = aether_stream_feed(&parser, k_golden + split, sizeof(k_golden) - split,
                                    sizeof(k_golden));
        CHECK(result.status == AETHER_STREAM_FRAME_READY);
        CHECK(result.consumed == sizeof(k_golden) - split);
        CHECK(result.frame.payload_size == 3 && result.frame.payload[2] == 0xc3);
        {
            const uint8_t* borrowed = result.frame.payload;
            result = aether_stream_feed(&parser, k_golden, sizeof(k_golden), sizeof(k_golden));
            CHECK(result.status == AETHER_STREAM_FRAME_READY && result.consumed == 0);
            CHECK(result.frame.payload == borrowed && borrowed[0] == 0xa1);
        }
        CHECK(aether_stream_consume(&parser) == AETHER_STREAM_PROGRESS);
        CHECK(aether_stream_buffered(&parser) == 0);
    }
    {
        uint8_t pair[78];
        memcpy(pair, k_golden, sizeof(k_golden));
        memcpy(pair + sizeof(k_golden), k_golden, sizeof(k_golden));
        result = aether_stream_feed(&parser, pair, sizeof(pair), sizeof(pair));
        CHECK(result.status == AETHER_STREAM_FRAME_READY && result.consumed == sizeof(k_golden));
        CHECK(aether_stream_consume(&parser) == AETHER_STREAM_PROGRESS);
        result =
            aether_stream_feed(&parser, pair + sizeof(k_golden), sizeof(k_golden), sizeof(pair));
        CHECK(result.status == AETHER_STREAM_FRAME_READY && result.consumed == sizeof(k_golden));
        CHECK(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
        pair[sizeof(k_golden) - 1] ^= 1;
        result = aether_stream_feed(&parser, pair, sizeof(pair), sizeof(pair));
        CHECK(result.status == AETHER_STREAM_FRAME_READY && result.rejected == 1);
        CHECK(result.consumed == sizeof(pair));
        CHECK(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
    }
    {
        const uint8_t noise[] = {0, 255, 'A', 'A', 'T', 'A'};
        result = aether_stream_feed(&parser, noise, sizeof(noise), sizeof(noise));
        CHECK(result.status == AETHER_STREAM_PROGRESS && result.consumed == sizeof(noise));
        CHECK(aether_stream_feed(&parser, k_golden, sizeof(k_golden), sizeof(k_golden)).status ==
              AETHER_STREAM_FRAME_READY);
        CHECK(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
    }
    {
        uint8_t outer[77];
        uint8_t nested[41] = {0};
        memcpy(nested, k_golden, sizeof(k_golden));
        CHECK(aether_wire_encode(k_metadata, nested, sizeof(nested), outer, sizeof(outer), 128)
                  .status == AETHER_WIRE_OK);
        outer[sizeof(outer) - 1] ^= 1;
        result = aether_stream_feed(&parser, outer, sizeof(outer), sizeof(outer));
        CHECK(result.status == AETHER_STREAM_FRAME_READY && result.rejected == 1);
        CHECK(result.frame.payload[0] == 0xa1 && result.consumed == sizeof(outer));
        CHECK(aether_stream_consume(&parser) == AETHER_STREAM_PROGRESS);
        CHECK(aether_stream_buffered(&parser) == 6);
        CHECK(aether_stream_feed(&parser, k_golden, sizeof(k_golden), sizeof(k_golden)).status ==
              AETHER_STREAM_FRAME_READY);
        CHECK(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
    }
    result = aether_stream_feed(&parser, k_golden, 35, 35);
    CHECK(result.status == AETHER_STREAM_PROGRESS && aether_stream_buffered(&parser) == 35);
    CHECK(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_buffered(&parser) == 0);
    CHECK(aether_stream_feed(&parser, k_golden, sizeof(k_golden), sizeof(k_golden)).status ==
          AETHER_STREAM_FRAME_READY);
    CHECK(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
    {
        uint8_t oversized[39];
        memcpy(oversized, k_golden, sizeof(oversized));
        memset(oversized + 28, 255, 4);
        CHECK(
            aether_stream_feed(&parser, oversized, sizeof(oversized), sizeof(oversized)).rejected ==
            1);
        CHECK(aether_stream_feed(&parser, k_golden, sizeof(k_golden), 0).consumed == 0);
        CHECK(aether_stream_feed(&parser, k_golden, sizeof(k_golden), sizeof(k_golden)).status ==
              AETHER_STREAM_FRAME_READY);
        CHECK(aether_stream_reset(&parser) == AETHER_STREAM_PROGRESS);
    }
    CHECK(aether_stream_feed(&parser, NULL, 1, 1).status == AETHER_STREAM_INVALID_ARGUMENT);
    CHECK(aether_stream_feed(&parser, storage, sizeof(storage), 1).status ==
          AETHER_STREAM_INVALID_ARGUMENT);
    CHECK(aether_stream_feed(&parser, (const uint8_t*)&parser, sizeof(parser), 1).status ==
          AETHER_STREAM_INVALID_ARGUMENT);
}

static void interleaved_checks(void)
{
    uint8_t first_storage[39];
    uint8_t second_storage[39];
    uint8_t second_frame[39];
    uint8_t different_payload[3] = {9, 8, 7};
    aether_stream first;
    aether_stream second;
    size_t i;
    aether_wire_metadata metadata = k_metadata;
    metadata.contract_id = 99;
    CHECK(aether_wire_encode(metadata, different_payload, 3, second_frame, sizeof(second_frame), 3)
              .status == AETHER_WIRE_OK);
    CHECK(aether_stream_init(&first, first_storage, sizeof(first_storage), 3) ==
          AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_init(&second, second_storage, sizeof(second_storage), 3) ==
          AETHER_STREAM_PROGRESS);
    for (i = 0; i < sizeof(k_golden); ++i)
    {
        aether_stream_result one =
            aether_stream_feed(&first, k_golden + i, sizeof(k_golden) - i, 1);
        aether_stream_result two =
            aether_stream_feed(&second, second_frame + i, sizeof(second_frame) - i, 1);
        CHECK(one.consumed == 1 && two.consumed == 1);
        if (i + 1 != sizeof(k_golden))
        {
            CHECK(one.status == AETHER_STREAM_PROGRESS && two.status == AETHER_STREAM_PROGRESS);
        }
        else
        {
            CHECK(one.status == AETHER_STREAM_FRAME_READY &&
                  two.status == AETHER_STREAM_FRAME_READY);
            CHECK(one.frame.metadata.contract_id == k_metadata.contract_id);
            CHECK(two.frame.metadata.contract_id == 99);
            CHECK(one.frame.payload[0] == 0xa1 && two.frame.payload[0] == 9);
        }
    }
    CHECK(aether_stream_consume(&second) == AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_reset(&second) == AETHER_STREAM_PROGRESS);
    CHECK(aether_stream_feed(&first, NULL, 0, 0).frame.payload[0] == 0xa1);
    CHECK(aether_stream_consume(&first) == AETHER_STREAM_PROGRESS);
}

int main(void)
{
    wire_checks();
    stream_checks();
    interleaved_checks();
    printf("pure C99 wire/stream checks passed; context=%zu bytes\n", sizeof(aether_stream));
    return 0;
}

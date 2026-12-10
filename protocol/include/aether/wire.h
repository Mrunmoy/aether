/* SPDX-License-Identifier: MIT */
#ifndef AETHER_WIRE_H
#define AETHER_WIRE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define AETHER_WIRE_HEADER_SIZE 32u
#define AETHER_WIRE_OVERHEAD 36u
#define AETHER_WIRE_VERSION 1u

    typedef enum aether_wire_kind
    {
        AETHER_WIRE_MESSAGE = 1,
        AETHER_WIRE_NOTIFICATION = 2,
        AETHER_WIRE_REQUEST = 3,
        AETHER_WIRE_RESPONSE = 4,
        AETHER_WIRE_CANCELLATION = 5
    } aether_wire_kind;

    typedef enum aether_wire_status
    {
        AETHER_WIRE_OK = 0,
        AETHER_WIRE_INVALID_ARGUMENT = 1,
        AETHER_WIRE_INSUFFICIENT_CAPACITY = 2,
        AETHER_WIRE_INCOMPLETE = 3,
        AETHER_WIRE_MALFORMED = 4,
        AETHER_WIRE_UNSUPPORTED_VERSION = 5,
        AETHER_WIRE_INTEGRITY_FAILURE = 6,
        AETHER_WIRE_PAYLOAD_LIMIT = 7
    } aether_wire_status;

    typedef struct aether_wire_metadata
    {
        aether_wire_kind kind;
        uint64_t generation;
        uint64_t correlation;
        uint32_t contract_id;
    } aether_wire_metadata;

    typedef struct aether_wire_encode_result
    {
        aether_wire_status status;
        size_t size;
    } aether_wire_encode_result;

    /* Successful views borrow input storage. Failure returns zero metadata, null
     * payload, zero payload_size and zero consumed. Native structs are never wire ABI. */
    typedef struct aether_wire_decode_result
    {
        aether_wire_status status;
        aether_wire_metadata metadata;
        const uint8_t* payload;
        size_t payload_size;
        size_t consumed;
    } aether_wire_decode_result;

    /* Null pointers are valid only for empty spans. Spans must be valid, stable and
     * disjoint. Validation failure leaves output untouched. Publication is external. */
    aether_wire_encode_result aether_wire_encode(aether_wire_metadata metadata,
                                                 const uint8_t* payload, size_t payload_size,
                                                 uint8_t* output, size_t output_capacity,
                                                 uint32_t max_payload);

    /* Decode one bounded complete envelope; trailing bytes remain unconsumed.
     * CRC detects corruption, not authentication. Input must remain stable. */
    aether_wire_decode_result aether_wire_decode(const uint8_t* input, size_t input_size,
                                                 uint32_t max_payload);

#ifdef __cplusplus
}
#endif
#endif

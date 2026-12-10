/* SPDX-License-Identifier: MIT */
#ifndef AETHER_NEGOTIATION_H
#define AETHER_NEGOTIATION_H
#include "aether/wire.h"
#ifdef __cplusplus
extern "C"
{
#endif

#define AETHER_NEGOTIATION_CONTRACT UINT32_C(0)
#define AETHER_NEGOTIATION_OFFER_SIZE 12u
#define AETHER_NEGOTIATION_ACK_SIZE 16u
#define AETHER_NEGOTIATION_REMOTE_VERSION UINT32_C(0x80000101)
#define AETHER_NEGOTIATION_REMOTE_MALFORMED UINT32_C(0x80000102)
#define AETHER_NEGOTIATION_REMOTE_PAYLOAD UINT32_C(0x80000103)
#define AETHER_NEGOTIATION_REMOTE_BUSY UINT32_C(0x80000104)

    typedef enum aether_negotiation_status
    {
        AETHER_NEGOTIATION_OK,
        AETHER_NEGOTIATION_INVALID_ARGUMENT,
        AETHER_NEGOTIATION_MALFORMED,
        AETHER_NEGOTIATION_UNSUPPORTED_VERSION,
        AETHER_NEGOTIATION_PAYLOAD_LIMIT,
        AETHER_NEGOTIATION_BUSY
    } aether_negotiation_status;

    typedef struct aether_negotiation_offer
    {
        uint8_t minimum_version;
        uint8_t maximum_version;
        uint32_t max_payload;
    } aether_negotiation_offer;

    typedef struct aether_negotiation_offer_result
    {
        aether_negotiation_status status;
        aether_negotiation_offer offer;
    } aether_negotiation_offer_result;

    typedef struct aether_negotiation_result
    {
        aether_negotiation_status status;
        uint8_t version;
        uint32_t max_payload;
    } aether_negotiation_result;

    typedef struct aether_negotiation_encode_result
    {
        aether_negotiation_status status;
        size_t size;
    } aether_negotiation_encode_result;

    /* Fixed payload codecs, not full envelope encoders. Output rejection is atomic.
     * Control requests/responses use contract0 and the existing version1 envelope.
     * Local selection supports only version1; max_payload must be >=16. */
    aether_negotiation_encode_result aether_negotiation_encode_offer(aether_negotiation_offer offer,
                                                                     uint8_t* output,
                                                                     size_t capacity);
    aether_negotiation_offer_result aether_negotiation_decode_offer(const uint8_t* input,
                                                                    size_t size);
    aether_negotiation_result aether_negotiation_select(aether_negotiation_offer offer,
                                                        uint32_t local_max_payload);
    aether_negotiation_encode_result
    aether_negotiation_encode_ack(aether_negotiation_result agreement, uint8_t* output,
                                  size_t capacity);
    /* Checks selected version/limit against the exact original offer. Envelope
     * generation, contract, correlation and deadline must be checked by the caller. */
    aether_negotiation_result aether_negotiation_decode_ack(aether_negotiation_offer original,
                                                            const uint8_t* input, size_t size);

    /* RPC adapters often separate status from response application bytes. This helper
     * validates the same ACK without requiring callers to rebuild its status prefix. */
    aether_negotiation_result aether_negotiation_decode_response(aether_negotiation_offer original,
                                                                 uint32_t remote_status,
                                                                 const uint8_t* payload,
                                                                 size_t size);

#ifdef __cplusplus
}
#endif
#endif

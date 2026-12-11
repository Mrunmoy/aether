/* SPDX-License-Identifier: MIT */
#include "aether/negotiation.h"

static uint32_t get32(const uint8_t* input)
{
    return (uint32_t)input[0] | ((uint32_t)input[1] << 8) | ((uint32_t)input[2] << 16) |
           ((uint32_t)input[3] << 24);
}
static void put32(uint8_t* output, uint32_t value)
{
    size_t i;
    for (i = 0; i < 4; ++i)
    {
        output[i] = (uint8_t)(value >> (8 * i));
    }
}
static int valid_offer(aether_negotiation_offer offer)
{
    return offer.minimum_version != 0 && offer.minimum_version <= offer.maximum_version &&
           offer.max_payload >= AETHER_NEGOTIATION_ACK_SIZE;
}
static aether_negotiation_result failure(aether_negotiation_status status)
{
    aether_negotiation_result result = {status, 0, 0};
    return result;
}

aether_negotiation_encode_result aether_negotiation_encode_offer(aether_negotiation_offer offer,
                                                                 uint8_t* output, size_t capacity)
{
    size_t i;
    aether_negotiation_encode_result result = {AETHER_NEGOTIATION_INVALID_ARGUMENT, 0};
    if (!valid_offer(offer) || output == NULL || capacity < AETHER_NEGOTIATION_OFFER_SIZE)
    {
        return result;
    }
    for (i = 0; i < AETHER_NEGOTIATION_OFFER_SIZE; ++i)
    {
        output[i] = 0;
    }
    output[0] = offer.minimum_version;
    output[1] = offer.maximum_version;
    put32(output + 4, offer.max_payload);
    result.status = AETHER_NEGOTIATION_OK;
    result.size = AETHER_NEGOTIATION_OFFER_SIZE;
    return result;
}

aether_negotiation_offer_result aether_negotiation_decode_offer(const uint8_t* input, size_t size)
{
    aether_negotiation_offer_result result = {AETHER_NEGOTIATION_MALFORMED, {0, 0, 0}};
    if (input == NULL || size != AETHER_NEGOTIATION_OFFER_SIZE || input[0] == 0 ||
        input[0] > input[1] || input[2] != 0 || input[3] != 0 || get32(input + 8) != 0)
    {
        return result;
    }
    if (get32(input + 4) < AETHER_NEGOTIATION_ACK_SIZE)
    {
        result.status = AETHER_NEGOTIATION_PAYLOAD_LIMIT;
        return result;
    }
    result.status = AETHER_NEGOTIATION_OK;
    result.offer = (aether_negotiation_offer){input[0], input[1], get32(input + 4)};
    return result;
}

aether_negotiation_result aether_negotiation_select(aether_negotiation_offer offer,
                                                    uint32_t local_max_payload)
{
    aether_negotiation_result result;
    if (!valid_offer(offer) || local_max_payload < AETHER_NEGOTIATION_ACK_SIZE)
    {
        return failure(AETHER_NEGOTIATION_INVALID_ARGUMENT);
    }
    if (offer.minimum_version > AETHER_WIRE_VERSION || offer.maximum_version < AETHER_WIRE_VERSION)
    {
        return failure(AETHER_NEGOTIATION_UNSUPPORTED_VERSION);
    }
    result.status = AETHER_NEGOTIATION_OK;
    result.version = AETHER_WIRE_VERSION;
    result.max_payload =
        offer.max_payload < local_max_payload ? offer.max_payload : local_max_payload;
    return result;
}

aether_negotiation_encode_result aether_negotiation_encode_ack(aether_negotiation_result agreement,
                                                               uint8_t* output, size_t capacity)
{
    uint32_t status;
    size_t i;
    aether_negotiation_encode_result result = {AETHER_NEGOTIATION_INVALID_ARGUMENT, 0};
    if (output == NULL || capacity < AETHER_NEGOTIATION_ACK_SIZE)
    {
        return result;
    }
    switch (agreement.status)
    {
        case AETHER_NEGOTIATION_OK:
            if (agreement.version != AETHER_WIRE_VERSION ||
                agreement.max_payload < AETHER_NEGOTIATION_ACK_SIZE)
            {
                return result;
            }
            status = 0;
            break;
        case AETHER_NEGOTIATION_MALFORMED: status = AETHER_NEGOTIATION_REMOTE_MALFORMED; break;
        case AETHER_NEGOTIATION_UNSUPPORTED_VERSION:
            status = AETHER_NEGOTIATION_REMOTE_VERSION;
            break;
        case AETHER_NEGOTIATION_PAYLOAD_LIMIT: status = AETHER_NEGOTIATION_REMOTE_PAYLOAD; break;
        case AETHER_NEGOTIATION_BUSY: status = AETHER_NEGOTIATION_REMOTE_BUSY; break;
        default: return result;
    }
    for (i = 0; i < AETHER_NEGOTIATION_ACK_SIZE; ++i)
    {
        output[i] = 0;
    }
    put32(output, status);
    if (status == 0)
    {
        output[4] = agreement.version;
        put32(output + 8, agreement.max_payload);
    }
    result.status = AETHER_NEGOTIATION_OK;
    result.size = AETHER_NEGOTIATION_ACK_SIZE;
    return result;
}

aether_negotiation_result aether_negotiation_decode_ack(aether_negotiation_offer original,
                                                        const uint8_t* input, size_t size)
{
    uint32_t remote;
    uint32_t maximum;
    if (!valid_offer(original))
    {
        return failure(AETHER_NEGOTIATION_INVALID_ARGUMENT);
    }
    if (input == NULL || size != AETHER_NEGOTIATION_ACK_SIZE || input[5] != 0 || input[6] != 0 ||
        input[7] != 0 || get32(input + 12) != 0)
    {
        return failure(AETHER_NEGOTIATION_MALFORMED);
    }
    remote = get32(input);
    maximum = get32(input + 8);
    if (remote != 0)
    {
        if (input[4] != 0 || maximum != 0)
        {
            return failure(AETHER_NEGOTIATION_MALFORMED);
        }
        switch (remote)
        {
            case AETHER_NEGOTIATION_REMOTE_VERSION:
                return failure(AETHER_NEGOTIATION_UNSUPPORTED_VERSION);
            case AETHER_NEGOTIATION_REMOTE_MALFORMED: return failure(AETHER_NEGOTIATION_MALFORMED);
            case AETHER_NEGOTIATION_REMOTE_PAYLOAD:
                return failure(AETHER_NEGOTIATION_PAYLOAD_LIMIT);
            case AETHER_NEGOTIATION_REMOTE_BUSY: return failure(AETHER_NEGOTIATION_BUSY);
            default: return failure(AETHER_NEGOTIATION_MALFORMED);
        }
    }
    if (input[4] != AETHER_WIRE_VERSION || input[4] < original.minimum_version ||
        input[4] > original.maximum_version || maximum < AETHER_NEGOTIATION_ACK_SIZE ||
        maximum > original.max_payload)
    {
        return failure(AETHER_NEGOTIATION_MALFORMED);
    }
    return (aether_negotiation_result){AETHER_NEGOTIATION_OK, input[4], maximum};
}

aether_negotiation_result aether_negotiation_decode_response(aether_negotiation_offer original,
                                                             uint32_t remote_status,
                                                             const uint8_t* payload, size_t size)
{
    uint8_t ack[AETHER_NEGOTIATION_ACK_SIZE];
    size_t i;
    if (payload == NULL || size != AETHER_NEGOTIATION_ACK_SIZE - 4)
    {
        return failure(AETHER_NEGOTIATION_MALFORMED);
    }
    put32(ack, remote_status);
    for (i = 0; i < size; ++i)
    {
        ack[4 + i] = payload[i];
    }
    return aether_negotiation_decode_ack(original, ack, sizeof(ack));
}

/* SPDX-License-Identifier: MIT */
#include "aether/negotiation.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void check(int condition, int line)
{
    if (!condition)
    {
        fprintf(stderr, "Negotiation check failed at line %d\n", line);
        exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
int main(void)
{
    const uint8_t offer_golden[12] = {1, 1, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t ack_golden[16] = {0, 0, 0, 0, 1, 0, 0, 0, 32, 0, 0, 0, 0, 0, 0, 0};
    aether_negotiation_offer offer = {1, 1, 64};
    aether_negotiation_result agreement;
    uint8_t encoded[16];
    uint8_t invalid[16];
    size_t size;
    CHECK(aether_negotiation_encode_offer(offer, encoded, sizeof(encoded)).status ==
          AETHER_NEGOTIATION_OK);
    CHECK(memcmp(encoded, offer_golden, sizeof(offer_golden)) == 0);
    CHECK(aether_negotiation_decode_offer(encoded, sizeof(offer_golden)).offer.max_payload == 64);
    agreement = aether_negotiation_select(offer, 32);
    CHECK(agreement.status == AETHER_NEGOTIATION_OK && agreement.version == 1 &&
          agreement.max_payload == 32);
    CHECK(aether_negotiation_encode_ack(agreement, encoded, sizeof(encoded)).status ==
          AETHER_NEGOTIATION_OK);
    CHECK(memcmp(encoded, ack_golden, sizeof(encoded)) == 0);
    CHECK(aether_negotiation_decode_ack(offer, encoded, sizeof(encoded)).max_payload == 32);
    for (size = 0; size < sizeof(offer_golden); ++size)
    {
        CHECK(aether_negotiation_decode_offer(offer_golden, size).status ==
              AETHER_NEGOTIATION_MALFORMED);
    }
    for (size = 0; size < sizeof(ack_golden); ++size)
    {
        CHECK(aether_negotiation_decode_ack(offer, ack_golden, size).status ==
              AETHER_NEGOTIATION_MALFORMED);
    }
    CHECK(aether_negotiation_encode_ack(agreement, encoded, 15).status ==
          AETHER_NEGOTIATION_INVALID_ARGUMENT);
    CHECK(memcmp(encoded, ack_golden, sizeof(encoded)) == 0);
    CHECK(aether_negotiation_encode_offer(offer, encoded, 11).status ==
          AETHER_NEGOTIATION_INVALID_ARGUMENT);
    CHECK(memcmp(encoded, ack_golden, sizeof(encoded)) == 0);
    CHECK(aether_negotiation_decode_ack(offer, NULL, 16).status == AETHER_NEGOTIATION_MALFORMED);
    CHECK(aether_negotiation_decode_offer(NULL, 12).status == AETHER_NEGOTIATION_MALFORMED);
    memcpy(invalid, ack_golden, 16);
    invalid[8] = 65;
    CHECK(aether_negotiation_decode_ack(offer, invalid, 16).status == AETHER_NEGOTIATION_MALFORMED);
    memcpy(invalid, offer_golden, 12);
    invalid[2] = 1;
    CHECK(aether_negotiation_decode_offer(invalid, 12).status == AETHER_NEGOTIATION_MALFORMED);
    memcpy(invalid, offer_golden, 12);
    invalid[4] = 15;
    CHECK(aether_negotiation_decode_offer(invalid, 12).status == AETHER_NEGOTIATION_PAYLOAD_LIMIT);
    offer.minimum_version = 2;
    offer.maximum_version = 3;
    agreement = aether_negotiation_select(offer, 32);
    CHECK(agreement.status == AETHER_NEGOTIATION_UNSUPPORTED_VERSION);
    CHECK(aether_negotiation_encode_ack(agreement, encoded, 16).status == AETHER_NEGOTIATION_OK);
    CHECK(encoded[0] == 1 && encoded[1] == 1 && encoded[2] == 0 && encoded[3] == 128);
    CHECK(aether_negotiation_decode_ack(offer, encoded, 16).status ==
          AETHER_NEGOTIATION_UNSUPPORTED_VERSION);
    agreement.status = AETHER_NEGOTIATION_BUSY;
    CHECK(aether_negotiation_encode_ack(agreement, encoded, 16).status == AETHER_NEGOTIATION_OK);
    CHECK(aether_negotiation_decode_ack(offer, encoded, 16).status == AETHER_NEGOTIATION_BUSY);
    encoded[8] = 16;
    CHECK(aether_negotiation_decode_ack(offer, encoded, 16).status == AETHER_NEGOTIATION_MALFORMED);
    offer.minimum_version = 1;
    offer.maximum_version = 255;
    CHECK(aether_negotiation_select(offer, 16).max_payload == 16);
    CHECK(aether_negotiation_select(offer, 15).status == AETHER_NEGOTIATION_INVALID_ARGUMENT);
    puts("bounded protocol negotiation checks passed");
    return 0;
}

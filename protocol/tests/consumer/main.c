/* SPDX-License-Identifier: MIT */
#include <aether/stream.h>
int main(void)
{
    uint8_t encoded[AETHER_WIRE_OVERHEAD];
    uint8_t storage[AETHER_WIRE_OVERHEAD];
    aether_wire_metadata metadata = {AETHER_WIRE_NOTIFICATION, 1, 0, 42};
    aether_stream parser;
    aether_stream_result result;
    if (aether_wire_encode(metadata, NULL, 0, encoded, sizeof(encoded), 0).status != AETHER_WIRE_OK)
    {
        return 1;
    }
    if (aether_stream_init(&parser, storage, sizeof(storage), 0) != AETHER_STREAM_PROGRESS)
    {
        return 2;
    }
    result = aether_stream_feed(&parser, encoded, sizeof(encoded), sizeof(encoded));
    if (result.status != AETHER_STREAM_FRAME_READY || result.frame.metadata.contract_id != 42)
    {
        return 3;
    }
    return aether_stream_consume(&parser) == AETHER_STREAM_PROGRESS ? 0 : 4;
}

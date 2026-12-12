/* SPDX-License-Identifier: MIT */
#include "c_codec.h"

#include "measurement_core.h"
int h743_c_reply(const uint8_t* input, size_t length, uint8_t* output, size_t capacity,
                 uint32_t expected)
{
    measurement_exchange_request request = {0};
    measurement_exchange_response response = {0};
    size_t size = 0;
    if (measurement_decode_exchange_request(input, length, &request) != MEASUREMENT_OK ||
        request.reading.sequence != expected ||
        request.reading.checksum != (expected ^ UINT32_C(0xa531)))
        return 0;
    response.result.sequence = request.reading.sequence;
    response.result.checksum = request.reading.checksum ^ UINT32_C(0x1357);
    return measurement_encode_exchange_response(&response, output, capacity, &size) ==
               MEASUREMENT_OK &&
           size == 14;
}

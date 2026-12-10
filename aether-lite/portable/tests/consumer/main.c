/* SPDX-License-Identifier: MIT */
#include <aether/lite.h>
int main(void)
{
    aether_lite_context context;
    uint8_t rx[52];
    uint8_t tx[52];
    uint8_t response[16];
    aether_lite_config config = {1,          16, NULL,       0,        rx,
                                 sizeof(rx), tx, sizeof(tx), response, sizeof(response)};
    if (aether_lite_init(&context, config) != AETHER_LITE_OK)
    {
        return 1;
    }
    if (aether_lite_require_negotiation(&context) != AETHER_LITE_OK)
    {
        return 4;
    }
    if (aether_lite_tx_view(&context).size != 0)
    {
        return 2;
    }
    return aether_lite_shutdown(&context) == AETHER_LITE_OK ? 0 : 3;
}

/* Hosted transport harness only. Generated service itself performs no I/O. */
#include "cross_service.h"

#include <stdio.h>
int main(void)
{
    char line[256];
    cross_init();
    while (fgets(line, sizeof(line), stdin) != NULL)
    {
        uint8_t bytes[100];
        size_t size = 0, offset = 0;
        unsigned value;
        while (line[offset] != '\n' && line[offset] != '\0')
        {
            if (size == sizeof(bytes) || sscanf(line + offset, "%2x", &value) != 1)
                return 1;
            bytes[size++] = (uint8_t)value;
            offset += 2;
        }
        for (offset = 0; offset < size; ++offset)
        {
            aether_lite_feed_result result =
                aether_lite_feed(cross_runtime(), bytes + offset, 1, 1, 1);
            if (result.consumed != 1)
                return 2;
        }
        if (cross_notifications() != 0)
        {
            telemetry_ready_notification event = {0};
            event.value.samples.size = 1;
            event.value.samples.values[0] = 99;
            if (telemetry_send_ready(cross_runtime(), &event) != AETHER_LITE_OK)
                return 3;
        }
        for (;;)
        {
            aether_lite_tx_result view = aether_lite_tx_view(cross_runtime());
            if (view.size == 0)
                break;
            printf("%02x", (unsigned)view.data[0]);
            if (aether_lite_tx_consume(cross_runtime(), 1) != AETHER_LITE_OK)
                return 4;
        }
        putchar('\n');
        fflush(stdout);
    }
    return 0;
}

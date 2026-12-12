// SPDX-License-Identifier: MIT
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/cpu_load.h>
#include <zephyr/usb/usb_device.h>
extern "C"
{
#include "service.h"
    int aether_dma_init();
    void aether_dma_report();
}
static const device* usb = DEVICE_DT_GET(DT_NODELABEL(cdc_acm_uart0));
static h743_uart_fixture fixture;
int main()
{
    printk("AETHER_NATIVE_USB_BOOT cache=%u\n", (SCB->CCR >> 16) & 3U);
    if (aether_dma_init())
    {
        printk("AETHER_DMA_INIT_FAIL\n");
        return 3;
    }
    if (!device_is_ready(usb) || usb_enable(nullptr) != 0)
    {
        printk("AETHER_NATIVE_USB_INIT_FAIL\n");
        return 1;
    }
    printk("AETHER_NATIVE_USB_READY\n");
    uint32_t dtr = 0;
    do
    {
        uart_line_ctrl_get(usb, UART_LINE_CTRL_DTR, &dtr);
        k_msleep(1);
    } while (!dtr);
    if (h743_uart_fixture_init(&fixture, k_uptime_get_32()))
        return 2;
    const h743_uart_io io{nullptr,
                          [](void*, uint8_t* b) { return uart_poll_in(usb, b) == 0 ? 1 : 0; },
                          [](void*, uint8_t b) { return uart_fifo_fill(usb, &b, 1); }};
    uint32_t checkpoint = k_uptime_get_32(), disconnect_at = 0;
    unsigned recoveries = 0, sessions = 0;
    for (;;)
    {
        const uint32_t now = k_uptime_get_32();
        if (now - checkpoint >= 60000)
        {
            aether_dma_report();
            size_t free_stack = 0;
            int stack_rc = k_thread_stack_space_get(k_current_get(), &free_stack);
            printk("AETHER_USB_CHECKPOINT ms=%u sessions=%u recoveries=%u cpu_permille=%d "
                   "stack_free=%u stack_rc=%d allocations=0\n",
                   now, sessions, recoveries, cpu_load_get(true), (unsigned)free_stack, stack_rc);
            checkpoint = now;
        }
        if (fixture.note_value == 0xa743U && !fixture.note_pending && !disconnect_at)
            disconnect_at = now + 100;
        if (disconnect_at && static_cast<int32_t>(now - disconnect_at) >= 0)
        {
            fixture.note_value = 0;
            disconnect_at = 0;
            printk("AETHER_USB_SOFT_DISCONNECT ms=%u\n", now);
            if (usb_disable())
                return 4;
            k_msleep(1000);
            if (usb_enable(nullptr))
                return 5;
            ++recoveries;
            printk("AETHER_USB_REENABLE ms=%u\n", k_uptime_get_32());
        }
        const int result = h743_uart_fixture_progress(&fixture, io, k_uptime_get_32());
        if (result)
        {
            const char* end =
                result == 1 ? "AETHER H743 TERMINAL PASS\r\n" : "AETHER H743 TERMINAL FAIL\r\n";
            while (*end)
            {
                if (uart_fifo_fill(usb, (const uint8_t*)end, 1) == 1)
                    ++end;
                else
                    k_msleep(1);
            }
            aether_dma_report();
            printk("AETHER_NATIVE_USB_TERMINAL result=%d\n", result);
            if (result != 1)
                return 6;
            ++sessions;
            if (h743_uart_fixture_init(&fixture, k_uptime_get_32()))
                return 7;
        }
        k_yield();
    }
    return 0;
}

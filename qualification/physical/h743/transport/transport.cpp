// SPDX-License-Identifier: MIT
extern "C"
{
#include "service.h"
    void h743_finish(int);
    int h743_uart_try_read(uint8_t*);
    int h743_uart_try_write(uint8_t);
}
namespace
{
volatile uint32_t ticks;
h743_uart_fixture fixture;
} // namespace
extern "C" void SysTick_Handler()
{
    ticks = ticks + 1;
}
int main()
{
    *reinterpret_cast<volatile uint32_t*>(0xE000E014) = 64000 - 1;
    *reinterpret_cast<volatile uint32_t*>(0xE000E018) = 0;
    *reinterpret_cast<volatile uint32_t*>(0xE000E010) = 7;
    if (h743_uart_fixture_init(&fixture, ticks) != 0)
        h743_finish(1);
    const h743_uart_io io{nullptr, [](void*, uint8_t* byte) { return h743_uart_try_read(byte); },
                          [](void*, uint8_t byte) { return h743_uart_try_write(byte); }};
    for (;;)
    {
        const int result = h743_uart_fixture_progress(&fixture, io, ticks);
        if (result != 0)
            h743_finish(result == 1 ? 0 : 1);
        // Polling is intentional: sleeping until 1kHz SysTick could overrun a UART
        // without an interrupt RX ring at 115200 baud. No RX ISR is installed.
    }
}

// SPDX-License-Identifier: MIT
extern "C" void h743_write(const char*);
extern "C" void h743_finish(int);
int main()
{
    h743_write("AETHER H743 BOARD SMOKE HSI64 USART1 PA9 115200\r\n");
    h743_finish(0);
}

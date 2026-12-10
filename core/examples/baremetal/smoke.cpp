// SPDX-License-Identifier: MIT
#include "aether/core/channel.hpp"
#include "aether/core/wire.hpp"

#include <cstdint>

extern "C"
{
    extern std::uint32_t __data_start__;
    extern std::uint32_t __data_end__;
    extern std::uint32_t __data_load__;
    extern std::uint32_t __bss_start__;
    extern std::uint32_t __bss_end__;
}

namespace
{
[[noreturn]] void finish(std::uint32_t status)
{
    const std::uint32_t arguments[]{0x20026, status};
    register std::uint32_t operation asm("r0") = 0x20;
    register const std::uint32_t* parameter asm("r1") = arguments;
    asm volatile("bkpt 0xab" : "+r"(operation) : "r"(parameter) : "memory");
    while (true)
    {
    }
}
} // namespace

extern "C" [[noreturn]] void reset_handler()
{
    auto* source = &__data_load__;
    for (auto* destination = &__data_start__; destination != &__data_end__; ++destination)
    {
        *destination = *source++;
    }
    for (auto* destination = &__bss_start__; destination != &__bss_end__; ++destination)
    {
        *destination = 0;
    }

    using namespace aether::core;
    message_slot storage[1];
    channel messages(storage);
    const std::uint8_t payload[]{1, 2, 3, 4};
    if (messages.send(1, 9, payload) != error::ok || messages.send(1, 9, {}) != error::full)
    {
        finish(1);
    }
    std::uint8_t output[4]{};
    const auto received = messages.receive(1, output);
    if (received.status != error::ok || received.contract_id != 9 || received.size != 4)
    {
        finish(2);
    }
    for (unsigned i = 0; i < 4; ++i)
    {
        if (output[i] != payload[i])
        {
            finish(3);
        }
    }
    std::uint8_t encoded[40]{};
    const auto sent = encode_wire({wire_kind::message, 1, 0, 9}, payload, encoded, 4);
    if (sent.status != wire_status::ok)
    {
        finish(4);
    }
    const auto decoded = decode_wire(encoded, 4);
    if (decoded.status != wire_status::ok || decoded.payload.size() != 4)
    {
        finish(5);
    }
    if (messages.close(1) != error::ok || messages.reopen() != error::ok ||
        messages.send(1, 9, {}) != error::stale_generation)
    {
        finish(6);
    }
    finish(0);
}

asm(".section .vectors,\"a\",%progbits\n"
    ".word 0x20004000\n"
    ".word reset_handler\n"
    ".previous\n");

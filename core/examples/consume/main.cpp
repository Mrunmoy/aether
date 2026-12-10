// SPDX-License-Identifier: MIT
#include <aether/core/channel.hpp>

int main()
{
    aether::core::message_slot storage[1];
    aether::core::channel channel(storage);
    const auto generation = channel.generation();
    const std::uint8_t payload[]{1, 2, 3};
    if (channel.send(generation, 7, payload) != aether::core::error::ok)
    {
        return 1;
    }
    std::uint8_t output[3]{};
    const auto result = channel.receive(generation, output);
    if (result.status != aether::core::error::ok || result.contract_id != 7 || result.size != 3)
    {
        return 2;
    }
    for (unsigned i = 0; i < 3; ++i)
    {
        if (output[i] != payload[i])
        {
            return 3;
        }
    }
    return 0;
}

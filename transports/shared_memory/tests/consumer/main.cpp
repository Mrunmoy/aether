// SPDX-License-Identifier: MIT
#include <aether/transports/shared_memory.hpp>
#ifdef WITH_SENDER
#include <aether/transports/shared_sender.hpp>
#endif
#include <array>

int main()
{
    using namespace aether::transports;
    alignas(k_shared_alignment) std::array<std::byte, 512> region{};
    if (initialize_shared_region(region, 1, 7) != shared_status::ok)
    {
        return 1;
    }
    shared_channel channel;
    if (channel.attach(region, 7) != shared_status::ok)
    {
        return 2;
    }
    const std::array<std::uint8_t, 3> payload{1, 2, 3};
#ifdef WITH_SENDER
    if (as_sender(channel).send(7, 42, payload) != aether::core::error::ok)
#else
    if (channel.send(42, payload) != shared_status::ok)
#endif
    {
        return 3;
    }
    std::array<std::uint8_t, 3> received{};
    const auto result = channel.receive(received);
    return result.status == shared_status::ok && result.contract_id == 42 &&
                   result.size == payload.size() && received == payload
               ? 0
               : 4;
}

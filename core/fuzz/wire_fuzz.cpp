// SPDX-License-Identifier: MIT
#include "aether/core/wire.hpp"

#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace aether::core;
    constexpr std::uint32_t k_limit = 256;
    const auto decoded = decode_wire({data, size}, k_limit);
    if (decoded.status != wire_status::ok)
    {
        if (decoded.consumed != 0 || !decoded.payload.empty())
        {
            std::abort();
        }
        return 0;
    }
    if (decoded.consumed > size || decoded.payload.size() > k_limit)
    {
        std::abort();
    }
    std::uint8_t output[k_limit + k_wire_overhead];
    const auto encoded = encode_wire(decoded.metadata, decoded.payload, output, k_limit);
    if (encoded.status != wire_status::ok || encoded.size != decoded.consumed)
    {
        std::abort();
    }
    for (std::size_t i = 0; i < encoded.size; ++i)
    {
        if (output[i] != data[i])
        {
            std::abort();
        }
    }
    return 0;
}

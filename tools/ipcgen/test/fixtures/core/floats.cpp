#include "floats_core.h"
#include "floats_core.hpp"

#include <array>
#include <bit>
#include <cstdlib>
#include <cstring>
#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
            std::abort();                                                                          \
    } while (false)
namespace api = aether::generated::floats;
int main()
{
    constexpr std::uint32_t small[] = {0x3f800000U, 0x80000000U, 0x7f800000U,
                                       1U,          0x7fc01234U, 0x7f801234U};
    constexpr std::uint64_t large[] = {0xc004000000000000ULL, 0x8000000000000000ULL,
                                       0xfff0000000000000ULL, 1ULL,
                                       0x7ff8000012345678ULL, 0x7ff0000012345678ULL};
    for (std::size_t i = 0; i < std::size(small); ++i)
    {
        api::sample value{std::bit_cast<float>(small[i]), std::bit_cast<double>(large[i])};
        std::array<std::uint8_t, 12> golden{};
        for (unsigned n = 0; n < 4; ++n)
            golden[n] = static_cast<std::uint8_t>(small[i] >> (8 * n));
        for (unsigned n = 0; n < 8; ++n)
            golden[n + 4] = static_cast<std::uint8_t>(large[i] >> (8 * n));
        std::array<std::uint8_t, 12> bytes{};
        CHECK(api::encode_sample(value, bytes).status == api::codec_status::ok);
        CHECK(bytes == golden);
        floats_sample c{};
        CHECK(floats_decode_sample(golden.data(), golden.size(), &c) == FLOATS_OK);
        std::uint32_t f;
        std::uint64_t d;
        std::memcpy(&f, &c.small, 4);
        std::memcpy(&d, &c.large, 8);
        CHECK(f == small[i] && d == large[i]);
        std::size_t size = 99;
        CHECK(floats_encode_sample(&c, bytes.data(), bytes.size(), &size) == FLOATS_OK &&
              size == 12);
        CHECK(bytes == golden);
        api::sample decoded{};
        CHECK(api::decode_sample(bytes, decoded) == api::codec_status::ok);
        CHECK(std::bit_cast<std::uint32_t>(decoded.small) == small[i]);
        CHECK(std::bit_cast<std::uint64_t>(decoded.large) == large[i]);
        bytes.fill(0x5a);
        const auto before = bytes;
        CHECK(api::encode_sample(value, {bytes.data(), 11}).status ==
              api::codec_status::insufficient_capacity);
        CHECK(bytes == before);
        size = 99;
        CHECK(floats_encode_sample(&c, bytes.data(), 11, &size) == FLOATS_CAPACITY && size == 99 &&
              bytes == before);
        CHECK(api::decode_sample({golden.data(), 11}, decoded) != api::codec_status::ok);
        CHECK(std::bit_cast<std::uint32_t>(decoded.small) == small[i]);
        CHECK(std::bit_cast<std::uint64_t>(decoded.large) == large[i]);
        CHECK(floats_decode_sample(golden.data(), 11, &c) == FLOATS_MALFORMED);
        std::memcpy(&f, &c.small, 4);
        std::memcpy(&d, &c.large, 8);
        CHECK(f == small[i] && d == large[i]);
    }
}

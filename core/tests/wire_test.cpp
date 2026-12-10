// SPDX-License-Identifier: MIT
#include "aether/core/wire.hpp"
#include "aether/wire.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
} // namespace

int main()
{
    using namespace aether::core;
    // Header and payload assembled from the specification, independent of codec.
    // CRC verified by Python zlib.crc32 over the first 35 bytes.
    constexpr std::array<std::uint8_t, 39> golden = {
        0x41, 0x54, 0x48, 0x52, 0x01, 0x03, 0x00, 0x00, 0x08, 0x07, 0x06, 0x05, 0x04,
        0x03, 0x02, 0x01, 0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11, 0x24, 0x23,
        0x22, 0x21, 0x03, 0x00, 0x00, 0x00, 0xa1, 0xb2, 0xc3, 0xfb, 0xe4, 0x55, 0xdd};
    const wire_metadata metadata{wire_kind::request, 0x0102030405060708ULL, 0x1112131415161718ULL,
                                 0x21222324U};
    const std::uint8_t payload[]{0xa1, 0xb2, 0xc3};
    std::array<std::uint8_t, 39> encoded{};
    auto result = encode_wire(metadata, payload, encoded, 3);
    CHECK(result.status == wire_status::ok);
    CHECK(result.size == golden.size());
    CHECK(encoded == golden);
    // Both language entry points share one C implementation and this independent vector.
    const aether_wire_metadata c_metadata{AETHER_WIRE_REQUEST, metadata.generation,
                                          metadata.correlation, metadata.contract_id};
    std::array<std::uint8_t, 39> c_encoded{};
    const auto c_result = aether_wire_encode(c_metadata, payload, sizeof(payload), c_encoded.data(),
                                             c_encoded.size(), 3);
    CHECK(c_result.status == AETHER_WIRE_OK && c_encoded == golden);
    const auto from_c = decode_wire(c_encoded, 3);
    CHECK(from_c.status == wire_status::ok && from_c.metadata.kind == wire_kind::request);
    CHECK(from_c.metadata.generation == metadata.generation);
    CHECK(from_c.metadata.correlation == metadata.correlation);
    CHECK(from_c.metadata.contract_id == metadata.contract_id);
    CHECK(from_c.payload.size() == 3 && from_c.payload[2] == 0xc3);
    const auto from_cpp = aether_wire_decode(encoded.data(), encoded.size(), 3);
    CHECK(from_cpp.status == AETHER_WIRE_OK && from_cpp.metadata.kind == AETHER_WIRE_REQUEST);
    CHECK(from_cpp.metadata.generation == metadata.generation);
    CHECK(from_cpp.metadata.correlation == metadata.correlation);
    CHECK(from_cpp.metadata.contract_id == metadata.contract_id);
    CHECK(from_cpp.payload_size == 3 && from_cpp.payload[2] == 0xc3);
    const auto decoded = decode_wire(golden, 3);
    CHECK(decoded.status == wire_status::ok);
    CHECK(decoded.consumed == golden.size());
    CHECK(decoded.metadata.generation == metadata.generation);
    CHECK(decoded.metadata.correlation == metadata.correlation);
    CHECK(decoded.metadata.contract_id == metadata.contract_id);
    CHECK(decoded.metadata.kind == metadata.kind);
    CHECK(decoded.payload.data() == golden.data() + k_wire_header_size);
    CHECK(decoded.payload.size() == 3);
    for (std::size_t length = 0; length < golden.size(); ++length)
    {
        auto incomplete = decode_wire(std::span(golden).first(length), 3);
        CHECK(incomplete.status == wire_status::incomplete);
        CHECK(incomplete.payload.empty());
        CHECK(incomplete.consumed == 0);
        CHECK(incomplete.metadata.generation == 0);
        CHECK(incomplete.metadata.kind == wire_kind::message);
    }
    for (std::size_t i = 0; i < golden.size(); ++i)
    {
        auto mutated = golden;
        mutated[i] ^= 0x80;
        const auto rejected = decode_wire(mutated, 3);
        CHECK(rejected.status != wire_status::ok);
        CHECK(rejected.payload.empty());
        CHECK(rejected.consumed == 0);
    }
    auto unsupported = golden;
    unsupported[4] = 2;
    CHECK(decode_wire(unsupported, 3).status == wire_status::unsupported_version);
    CHECK(decode_wire(golden, 2).status == wire_status::payload_limit);
    auto excessive = golden;
    for (std::size_t i = 28; i < 32; ++i)
    {
        excessive[i] = 255;
    }
    CHECK(decode_wire(excessive, 3).status == wire_status::payload_limit);
    CHECK(encode_wire(metadata, payload, encoded, 2).status == wire_status::payload_limit);
    CHECK(encoded == golden);
    CHECK(encode_wire(metadata, payload, std::span(encoded).first(38), 3).status ==
          wire_status::insufficient_capacity);
    CHECK(encoded == golden);
    auto invalid = metadata;
    invalid.generation = 0;
    CHECK(encode_wire(invalid, payload, encoded, 3).status == wire_status::invalid_argument);
    invalid = metadata;
    invalid.kind = static_cast<wire_kind>(255);
    CHECK(encode_wire(invalid, payload, encoded, 3).status == wire_status::invalid_argument);
    CHECK(encoded == golden);
    CHECK(encode_wire(metadata, std::span(encoded).first(3), encoded, 3).status ==
          wire_status::invalid_argument);
    CHECK(encoded == golden);
    CHECK(encode_wire(metadata, {}, {}, 0).status == wire_status::insufficient_capacity);

    std::uint8_t empty[36]{};
    auto boundaries = metadata;
    boundaries.generation = std::numeric_limits<std::uint64_t>::max();
    boundaries.correlation = std::numeric_limits<std::uint64_t>::max();
    boundaries.contract_id = std::numeric_limits<std::uint32_t>::max();
    for (std::uint8_t kind = 1; kind <= 5; ++kind)
    {
        boundaries.kind = static_cast<wire_kind>(kind);
        CHECK(encode_wire(boundaries, {}, empty, 0).status == wire_status::ok);
        const auto view = decode_wire(empty, 0);
        CHECK(view.status == wire_status::ok);
        CHECK(view.payload.empty());
        CHECK(view.metadata.generation == boundaries.generation);
        CHECK(view.metadata.correlation == boundaries.correlation);
        CHECK(view.metadata.contract_id == boundaries.contract_id);
        CHECK(view.metadata.kind == boundaries.kind);
    }
    std::array<std::uint8_t, 40> trailing{};
    for (std::size_t i = 0; i < golden.size(); ++i)
    {
        trailing[i] = golden[i];
    }
    CHECK(decode_wire(trailing, 3).consumed == golden.size());
    std::puts("wire codec checks passed");
}

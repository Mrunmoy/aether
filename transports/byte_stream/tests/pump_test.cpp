// SPDX-License-Identifier: MIT
#include "aether/transports/byte_stream.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace aether::transports;
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "pump line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(x) check((x), __LINE__)
struct fixture
{
    std::uint8_t tx[4]{1, 2, 3, 4};
    std::size_t offset{}, reads{}, writes{}, feeds{};
    byte_io_status status{byte_io_status::interrupted};
    bool blocked{true};
};
int main()
{
    fixture state;
    byte_io io{&state,
               [](void *c, std::span<std::uint8_t> out) noexcept
               {
                   auto &s = *static_cast<fixture *>(c);
                   ++s.reads;
                   std::memset(out.data(), 7, out.size());
                   return byte_io_result{byte_io_status::ok, out.size()};
               },
               [](void *c, std::span<const std::uint8_t> bytes) noexcept
               {
                   auto &s = *static_cast<fixture *>(c);
                   ++s.writes;
                   CHECK(bytes.front() == s.offset + 1);
                   return byte_io_result{s.status, s.status == byte_io_status::ok ? 1U : 0U};
               }};
    byte_endpoint endpoint{&state,
                           [](void *c) noexcept
                           {
                               auto &s = *static_cast<fixture *>(c);
                               return std::span<const std::uint8_t>(s.tx).subspan(s.offset);
                           },
                           [](void *c, std::size_t n) noexcept
                           {
                               static_cast<fixture *>(c)->offset += n;
                               return true;
                           },
                           [](void *c, std::span<const std::uint8_t> bytes, std::size_t) noexcept
                           {
                               auto &s = *static_cast<fixture *>(c);
                               ++s.feeds;
                               if (s.blocked)
                                   return byte_feed_result{byte_endpoint_status::backpressure};
                               return byte_feed_result{byte_endpoint_status::ok,
                                                       bytes.empty() ? 0U : 1U,
                                                       bytes.empty() ? 0U : 1U};
                           },
                           [](void *) noexcept { return true; }};
    std::uint8_t scratch[8]{};
    byte_stream_pump pump(io, endpoint, scratch);
    auto result = pump.progress({8, 4, 1, 2});
    CHECK(result.status == byte_pump_status::backpressure && result.interruptions == 1 &&
          state.offset == 0 && state.reads == 0);
    state.status = byte_io_status::would_block;
    result = pump.progress({8, 4, 1, 2});
    CHECK(result.would_block == 1 && state.offset == 0);
    state.status = byte_io_status::ok;
    state.blocked = false;
    result = pump.progress({8, 4, 1, 2});
    CHECK(result.written == 1 && result.read == 8 && result.consumed == 1 && pump.buffered() == 7);
    const auto reads = state.reads;
    result = pump.progress({8, 4, 1, 0});
    CHECK(result.io_calls == 0 && result.consumed == 1 && pump.buffered() == 6 &&
          state.reads == reads);
    CHECK(pump.reset_rx() && pump.buffered() == 0 && state.offset == 1);
    result = pump.progress({0, 4, 0, 1});
    CHECK(result.written == 1 && result.io_calls == 1 && result.frames == 0);
    byte_stream_pump invalid({}, endpoint, scratch);
    CHECK(invalid.progress({}).status == byte_pump_status::invalid_argument && !invalid.reset_rx());
    std::puts("bounded pump partial IO, interruption, budgets, retained RX and reset passed");
}

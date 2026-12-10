// SPDX-License-Identifier: MIT
#pragma once
#include "aether/core/stream_rpc.hpp"
namespace aether::transports
{
enum class byte_io_status
{
    ok,
    would_block,
    interrupted,
    closed,
    failure
};
struct byte_io_result
{
    byte_io_status status;
    std::size_t bytes{};
};
struct byte_io
{
    void *context{};
    byte_io_result (*read)(void *, std::span<std::uint8_t>) noexcept {};
    byte_io_result (*write)(void *, std::span<const std::uint8_t>) noexcept {};
};
enum class byte_endpoint_status
{
    ok,
    backpressure,
    failure
};
struct byte_feed_result
{
    byte_endpoint_status status;
    std::size_t consumed{};
    std::size_t frames{};
};
struct byte_endpoint
{
    void *context{};
    std::span<const std::uint8_t> (*tx_view)(void *) noexcept {};
    bool (*tx_consume)(void *, std::size_t) noexcept {};
    byte_feed_result (*feed)(void *, std::span<const std::uint8_t>, std::size_t) noexcept {};
    bool (*reset_rx)(void *) noexcept {};
};
struct rpc_byte_endpoint
{
    core::stream_rpc_bridge &bridge;
    core::rpc_tracker &tracker;
    [[nodiscard]] byte_endpoint endpoint() noexcept;
};
enum class byte_pump_status
{
    ok,
    backpressure,
    closed,
    invalid_argument,
    io_failure,
    endpoint_failure
};
struct byte_pump_budget
{
    std::size_t read_bytes{}, write_bytes{}, frames{}, io_calls{2};
};
struct byte_pump_result
{
    byte_pump_status status{byte_pump_status::ok};
    std::size_t read{}, written{}, consumed{}, frames{}, io_calls{}, interruptions{}, would_block{};
};
/** Serialized caller-owned byte pump. Callbacks are bounded, nonblocking, noexcept,
 * nonreentrant, and retain no views. Endpoint and I/O contexts and exclusive scratch
 * storage must outlive this object; scratch must not alias endpoint storage. No
 * message queue, allocator, clock, thread, driver or hidden retries. Each progress
 * call makes at most one write and one read, subject to io_calls budget. RX scratch
 * retains any unconsumed suffix and stops further reads until consumed.
 */
class byte_stream_pump
{
  public:
    byte_stream_pump(byte_io io, byte_endpoint endpoint, std::span<std::uint8_t> scratch) noexcept;
    byte_stream_pump(const byte_stream_pump &) = delete;
    byte_stream_pump &operator=(const byte_stream_pump &) = delete;
    [[nodiscard]] byte_pump_result progress(byte_pump_budget budget) noexcept;
    /// Explicit transport interruption/timeout recovery; stop device access first.
    /// Clears RX scratch and endpoint RX only; accepted TX and pending RPC survive.
    [[nodiscard]] bool reset_rx() noexcept;
    [[nodiscard]] std::size_t buffered() const noexcept;

  private:
    byte_io m_io;
    byte_endpoint m_endpoint;
    std::span<std::uint8_t> m_scratch;
    std::size_t m_begin{}, m_end{};
    bool m_valid{};
};
} // namespace aether::transports

// SPDX-License-Identifier: MIT
#pragma once
#include "aether/transports/byte_stream.hpp"

namespace aether::transports
{
/// Linux termios adapter. No allocation, retry loop, receiver thread or RX/TX queue.
/// Serialized access only. All pumps/views must stop before close/destruction.
/// Opening configures raw 8N1, no flow control, at a supported standard baud rate.
/// It does not assert DTR/RTS, reset hardware, flush data or restore prior settings.
class serial_device
{
  public:
    serial_device() noexcept = default;
    ~serial_device();
    serial_device(const serial_device &) = delete;
    serial_device &operator=(const serial_device &) = delete;
    /// Return 0 on success or an errno value. Existing open device returns EBUSY.
    /// Device path is explicit; no device discovery or physical access occurs implicitly.
    [[nodiscard]] int open(const char *path, unsigned baud) noexcept;
    void close() noexcept;
    [[nodiscard]] int native_handle() const noexcept;
    /// Nonowning callbacks; the device must outlive the pump. Readiness comes from
    /// poll/epoll on native_handle(), with caller-owned deadlines and reconnect.
    [[nodiscard]] byte_io io() noexcept;

  private:
    int m_fd{-1};
    static byte_io_result read_bytes(void *, std::span<std::uint8_t>) noexcept;
    static byte_io_result write_bytes(void *, std::span<const std::uint8_t>) noexcept;
};
} // namespace aether::transports

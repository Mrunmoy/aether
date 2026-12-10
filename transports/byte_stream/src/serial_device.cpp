// SPDX-License-Identifier: MIT
#include "aether/transports/serial_device.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <termios.h>

namespace aether::transports
{
namespace
{
speed_t speed(unsigned baud) noexcept
{
    switch (baud)
    {
        case 9600: return B9600;
        case 19200: return B19200;
        case 38400: return B38400;
        case 57600: return B57600;
        case 115200: return B115200;
        case 230400: return B230400;
        default: return static_cast<speed_t>(0);
    }
}
byte_io_result result(ssize_t count, bool reading) noexcept
{
    if (count > 0)
        return {byte_io_status::ok, static_cast<std::size_t>(count)};
    if (count == 0)
        return {reading ? byte_io_status::closed : byte_io_status::would_block, 0};
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return {byte_io_status::would_block, 0};
    if (errno == EINTR)
        return {byte_io_status::interrupted, 0};
    return {byte_io_status::failure, 0};
}
} // namespace
serial_device::~serial_device()
{
    close();
}
int serial_device::open(const char* path, unsigned baud) noexcept
{
    if (m_fd >= 0)
        return EBUSY;
    const auto rate = speed(baud);
    if (path == nullptr || *path == '\0' || rate == 0)
        return EINVAL;
    const int fd = ::open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return errno;
    termios settings{};
    int error = 0;
    if (::tcgetattr(fd, &settings) != 0)
        error = errno;
    if (error == 0)
    {
        ::cfmakeraw(&settings);
        settings.c_cflag &= ~static_cast<tcflag_t>(CSIZE | PARENB | CSTOPB | CRTSCTS);
        settings.c_cflag |= static_cast<tcflag_t>(CS8 | CLOCAL | CREAD);
        // VMIN=1 avoids a zero-length no-data read looking like EOF. O_NONBLOCK
        // keeps an empty live device at EAGAIN; reads never wait for this minimum.
        settings.c_cc[VMIN] = 1;
        settings.c_cc[VTIME] = 0;
        if (::cfsetispeed(&settings, rate) != 0 || ::cfsetospeed(&settings, rate) != 0 ||
            ::tcsetattr(fd, TCSANOW, &settings) != 0)
            error = errno;
    }
    if (error != 0)
    {
        (void)::close(fd);
        return error;
    }
    m_fd = fd;
    return 0;
}
void serial_device::close() noexcept
{
    if (m_fd >= 0)
        (void)::close(m_fd);
    m_fd = -1;
}
int serial_device::native_handle() const noexcept
{
    return m_fd;
}
byte_io serial_device::io() noexcept
{
    return {this, read_bytes, write_bytes};
}
byte_io_result serial_device::read_bytes(void* context, std::span<std::uint8_t> bytes) noexcept
{
    auto& device = *static_cast<serial_device*>(context);
    if (device.m_fd < 0)
        return {byte_io_status::closed, 0};
    if (bytes.empty())
        return {byte_io_status::ok, 0};
    return result(::read(device.m_fd, bytes.data(), bytes.size()), true);
}
byte_io_result serial_device::write_bytes(void* context,
                                          std::span<const std::uint8_t> bytes) noexcept
{
    auto& device = *static_cast<serial_device*>(context);
    if (device.m_fd < 0)
        return {byte_io_status::closed, 0};
    if (bytes.empty())
        return {byte_io_status::ok, 0};
    return result(::write(device.m_fd, bytes.data(), bytes.size()), false);
}
} // namespace aether::transports

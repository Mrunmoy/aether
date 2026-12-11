// SPDX-License-Identifier: MIT
#include "aether/transports/serial_device.hpp"

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <termios.h>
#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                   \
            std::abort();                                                                          \
        }                                                                                          \
    } while (false)
int main()
{
    using namespace aether::transports;
    serial_device device;
    CHECK(device.open(nullptr, 115200) == EINVAL);
    CHECK(device.open("/not/a/device", 12345) == EINVAL);
    CHECK(device.native_handle() == -1);
    // PTY only: no physical serial device is opened by this test.
    const int master = ::posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    CHECK(master >= 0);
    CHECK(::grantpt(master) == 0 && ::unlockpt(master) == 0);
    std::array<char, 128> path{};
    CHECK(::ptsname_r(master, path.data(), path.size()) == 0);
    CHECK(device.open(path.data(), 115200) == 0);
    CHECK(device.open(path.data(), 115200) == EBUSY);
    CHECK((::fcntl(device.native_handle(), F_GETFL) & O_NONBLOCK) != 0);
    CHECK((::fcntl(device.native_handle(), F_GETFD) & FD_CLOEXEC) != 0);
    termios settings{};
    CHECK(::tcgetattr(device.native_handle(), &settings) == 0);
    CHECK(::cfgetispeed(&settings) == B115200 && ::cfgetospeed(&settings) == B115200);
    CHECK((settings.c_lflag & (ICANON | ECHO | ISIG)) == 0);
    CHECK((settings.c_oflag & OPOST) == 0);
    CHECK((settings.c_cflag & (PARENB | CSTOPB | CRTSCTS)) == 0);
    CHECK(settings.c_cc[VMIN] == 1 && settings.c_cc[VTIME] == 0);
    auto io = device.io();
    std::array<std::uint8_t, 8> bytes{0, 10, 13, 17, 19, 127, 128, 255};
    std::array<std::uint8_t, 8> received{};
    CHECK(io.read(io.context, received).status == byte_io_status::would_block);
    CHECK(io.read(io.context, {}).status == byte_io_status::ok);
    CHECK(io.write(io.context, {}).status == byte_io_status::ok);
    CHECK(::write(master, bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size()));
    pollfd readable{device.native_handle(), POLLIN, 0};
    CHECK(::poll(&readable, 1, 1000) == 1);
    auto read = io.read(io.context, received);
    CHECK(read.status == byte_io_status::ok && read.bytes == bytes.size() && received == bytes);
    auto written = io.write(io.context, bytes);
    CHECK(written.status == byte_io_status::ok && written.bytes == bytes.size());
    readable = {master, POLLIN, 0};
    CHECK(::poll(&readable, 1, 1000) == 1);
    received.fill(0);
    CHECK(::read(master, received.data(), received.size()) == static_cast<ssize_t>(bytes.size()));
    CHECK(received == bytes);
    // Saturation must return to the caller rather than blocking or buffering.
    std::array<std::uint8_t, 4096> fill{};
    bool full = false;
    for (unsigned i = 0; i < 4096; ++i)
    {
        auto write = io.write(io.context, fill);
        CHECK(write.status == byte_io_status::ok || write.status == byte_io_status::would_block);
        if (write.status == byte_io_status::would_block)
        {
            full = true;
            break;
        }
    }
    CHECK(full);
    device.close();
    CHECK(device.native_handle() == -1);
    CHECK(io.read(io.context, received).status == byte_io_status::closed);
    CHECK(io.write(io.context, bytes).status == byte_io_status::closed);
    device.close();
    CHECK(device.open(path.data(), 9600) == 0);
    CHECK(::close(master) == 0);
    const auto disconnected = io.read(io.context, received);
    CHECK(disconnected.status == byte_io_status::closed ||
          disconnected.status == byte_io_status::failure);
    device.close();
    CHECK(device.open("/dev/null", 9600) == ENOTTY);
    CHECK(device.native_handle() == -1);
    std::puts(
        "Linux serial device PTY configuration, binary I/O, backpressure and lifecycle passed");
}

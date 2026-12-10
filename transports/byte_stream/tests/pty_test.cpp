// SPDX-License-Identifier: MIT
#include "aether/lite.h"
#include "aether/transports/byte_stream.hpp"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
using namespace aether::core;
using namespace aether::transports;
namespace
{
constexpr unsigned rounds = 100;
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "PTY line %d errno %d pid %d\n", line, errno, ::getpid());
        std::exit(1);
    }
}
#define CHECK(x) check((x), __LINE__)
std::uint64_t now()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}
struct io_state
{
    int fd;
    unsigned reads{}, writes{}, interruptions{};
};
byte_io_result result(ssize_t size)
{
    if (size > 0)
        return {byte_io_status::ok, static_cast<std::size_t>(size)};
    if (size == 0)
        return {byte_io_status::closed};
    if (errno == EINTR)
        return {byte_io_status::interrupted};
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return {byte_io_status::would_block};
    return {byte_io_status::failure};
}
byte_io io(io_state &state)
{
    return {&state,
            [](void *c, std::span<std::uint8_t> out) noexcept
            {
                auto &s = *static_cast<io_state *>(c);
                if (++s.reads % 11 == 0)
                {
                    ++s.interruptions;
                    return byte_io_result{byte_io_status::interrupted};
                }
                return result(::read(s.fd, out.data(), std::min<std::size_t>(out.size(), 5)));
            },
            [](void *c, std::span<const std::uint8_t> bytes) noexcept
            {
                auto &s = *static_cast<io_state *>(c);
                if (++s.writes % 13 == 0)
                {
                    ++s.interruptions;
                    return byte_io_result{byte_io_status::interrupted};
                }
                return result(::write(s.fd, bytes.data(), std::min<std::size_t>(bytes.size(), 3)));
            }};
}
void pause_io(std::uint64_t deadline)
{
    CHECK(now() < deadline);
    CHECK(::poll(nullptr, 0, 1) == 0);
}
struct service_state
{
    unsigned notifications{}, requests{}, outbound{};
};
std::uint32_t handler(void *context, aether_wire_kind kind, const std::uint8_t *request,
                      std::size_t size, std::uint8_t *response, std::size_t capacity,
                      std::size_t *produced)
{
    auto &state = *static_cast<service_state *>(context);
    *produced = 0;
    if (kind == AETHER_WIRE_NOTIFICATION)
    {
        CHECK(size == 64 && request[0] == 91 && request[63] == 53);
        ++state.notifications;
        return 0;
    }
    CHECK(kind == AETHER_WIRE_REQUEST && size == 1 && capacity >= 1 &&
          request[0] == state.requests);
    response[0] = request[0];
    *produced = 1;
    ++state.requests;
    return 42;
}
byte_endpoint endpoint(aether_lite_context &runtime)
{
    return {
        &runtime,
        [](void *c) noexcept
        {
            const auto tx = aether_lite_tx_view(static_cast<aether_lite_context *>(c));
            return std::span<const std::uint8_t>(tx.data, tx.size);
        },
        [](void *c, std::size_t n) noexcept
        {
            return aether_lite_tx_consume(static_cast<aether_lite_context *>(c), n) ==
                   AETHER_LITE_OK;
        },
        [](void *c, std::span<const std::uint8_t> bytes, std::size_t frames) noexcept
        {
            const auto fed = aether_lite_feed(static_cast<aether_lite_context *>(c), bytes.data(),
                                              bytes.size(), bytes.size(), frames);
            return byte_feed_result{fed.status == AETHER_LITE_OK ? byte_endpoint_status::ok
                                    : fed.status == AETHER_LITE_BACKPRESSURE
                                        ? byte_endpoint_status::backpressure
                                        : byte_endpoint_status::failure,
                                    fed.consumed, fed.frames};
        },
        [](void *c) noexcept
        { return aether_lite_reset_rx(static_cast<aether_lite_context *>(c)) == AETHER_LITE_OK; }};
}
void progress(byte_stream_pump &pump)
{
    const auto r = pump.progress({13, 11, 2, 2});
    CHECK(r.status == byte_pump_status::ok || r.status == byte_pump_status::backpressure);
    CHECK(r.read <= 13 && r.written <= 11 && r.frames <= 2 && r.io_calls <= 2);
}
void child(int fd, int stop)
{
    ::alarm(35);
    aether_lite_context runtime{};
    aether_lite_registration slots[2]{};
    std::uint8_t rx[100]{}, tx[100]{}, response[64]{}, scratch[17]{};
    CHECK(aether_lite_init(&runtime, {17, 64, slots, 2, rx, 100, tx, 100, response, 64}) ==
          AETHER_LITE_OK);
    service_state state;
    CHECK(aether_lite_register(&runtime, 42, handler, &state) == AETHER_LITE_OK);
    CHECK(aether_lite_register(&runtime, 77, handler, &state) == AETHER_LITE_OK);
    io_state transport{fd};
    byte_stream_pump pump(io(transport), endpoint(runtime), scratch);
    const auto deadline = now() + 30000000000ULL;
    std::size_t partial = 0;
    while (partial < 7)
    {
        const auto r = pump.progress({7 - partial, 0, 1, 1});
        CHECK(r.status == byte_pump_status::ok);
        partial += r.read;
        pause_io(deadline);
    }
    CHECK(pump.reset_rx());
    std::uint8_t partial_frame[100]{};
    const auto encoded = encode_wire({wire_kind::notification, 17, 0, 77}, {}, partial_frame, 64);
    CHECK(encoded.status == wire_status::ok && ::write(fd, partial_frame, 9) == 9);
    std::uint8_t notification[64]{};
    notification[0] = 91;
    notification[63] = 53;
    for (;;)
    {
        char done;
        const auto got = ::read(stop, &done, 1);
        if (got == 1)
            break;
        CHECK(got < 0 && (errno == EAGAIN || errno == EINTR));
        if (state.outbound < state.notifications && aether_lite_tx_view(&runtime).size == 0)
        {
            CHECK(aether_lite_send_notification(&runtime, 77, notification, 64) == AETHER_LITE_OK);
            ++state.outbound;
        }
        progress(pump);
        pause_io(deadline);
    }
    CHECK(state.notifications == rounds && state.requests == rounds && state.outbound == rounds &&
          transport.interruptions > 0);
    CHECK(aether_lite_tx_view(&runtime).size == 0);
    CHECK(aether_lite_shutdown(&runtime) == AETHER_LITE_OK);
    ::close(fd);
    ::close(stop);
    ::_exit(0);
}
struct notification_state
{
    bool blocked{true};
    unsigned accepted{}, retries{};
};
notification_disposition notify(void *context, std::uint32_t contract,
                                std::span<const std::uint8_t> bytes) noexcept
{
    auto &state = *static_cast<notification_state *>(context);
    CHECK(contract == 77 && bytes.size() == 64 && bytes[0] == 91 && bytes[63] == 53);
    if (state.blocked)
    {
        ++state.retries;
        return notification_disposition::backpressure;
    }
    ++state.accepted;
    state.blocked = true;
    return notification_disposition::accepted;
}
} // namespace
int main()
{
    ::alarm(40);
    const int master = ::posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    CHECK(master >= 0 && ::grantpt(master) == 0 && ::unlockpt(master) == 0);
    const auto *name = ::ptsname(master);
    CHECK(name);
    const int slave = ::open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    CHECK(slave >= 0);
    termios settings{};
    CHECK(::tcgetattr(slave, &settings) == 0);
    ::cfmakeraw(&settings);
    CHECK(::tcsetattr(slave, TCSANOW, &settings) == 0);
    int stop[2];
    CHECK(::pipe2(stop, O_NONBLOCK | O_CLOEXEC) == 0);
    const auto pid = ::fork();
    CHECK(pid >= 0);
    if (pid == 0)
    {
        ::close(master);
        ::close(stop[1]);
        child(slave, stop[0]);
    }
    ::close(slave);
    ::close(stop[0]);
    std::uint8_t tx[100]{}, rx[100]{}, scratch[19]{}, partial[100]{};
    notification_state notifications;
    stream_rpc_bridge bridge(17, tx, rx, 64, {&notifications, notify});
    pending_request slots[4];
    rpc_tracker tracker(bridge.sender(), slots);
    rpc_byte_endpoint adapter{bridge, tracker};
    io_state transport{master};
    byte_stream_pump pump(io(transport), adapter.endpoint(), scratch);
    const auto deadline = now() + 30000000000ULL;
    CHECK(encode_wire({wire_kind::notification, 17, 0, 77}, {}, partial, 64).status ==
          wire_status::ok);
    CHECK(::write(master, partial, 7) == 7);
    std::size_t seen = 0;
    while (seen < 9)
    {
        const auto r = pump.progress({9 - seen, 0, 1, 1});
        CHECK(r.status == byte_pump_status::ok);
        seen += r.read;
        pause_io(deadline);
    }
    CHECK(pump.reset_rx());
    std::uint8_t bytes[64]{};
    bytes[0] = 91;
    bytes[63] = 53;
    for (unsigned i = 0; i < rounds; ++i)
    {
        CHECK(bridge.notification_sender().send(17, 77, bytes) == error::ok);
        while (!bridge.tx_view().empty())
        {
            progress(pump);
            pause_io(deadline);
        }
        const auto value = static_cast<std::uint8_t>(i);
        const auto request = tracker.submit(42, {&value, 1});
        CHECK(request.status == rpc_status::ok);
        while (tracker.poll(request.key).status == rpc_status::pending ||
               notifications.accepted <= i)
        {
            const auto r = pump.progress({13, 11, 2, 2});
            CHECK(r.status == byte_pump_status::ok || r.status == byte_pump_status::backpressure);
            if (r.status == byte_pump_status::backpressure)
                notifications.blocked = false;
            pause_io(deadline);
        }
        std::uint8_t output{};
        const auto completed = tracker.take(request.key, {&output, 1});
        CHECK(completed.status == rpc_status::ok && completed.state == rpc_state::responded &&
              completed.remote_status == 42 && output == value);
    }
    CHECK(notifications.accepted == rounds && notifications.retries >= rounds &&
          transport.interruptions > 0);
    CHECK(::write(stop[1], "x", 1) == 1);
    ::close(stop[1]);
    int status = 0;
    CHECK(::waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(bridge.abort(tracker) == stream_rpc_status::ok);
    ::close(master);
    std::puts("PTY process: 100 RPC + 100 notifications each direction; 64-byte notifications; "
              "partial IO, injected EINTR, RX reset and backpressure passed");
}

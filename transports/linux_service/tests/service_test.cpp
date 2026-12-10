// SPDX-License-Identifier: MIT
#include "aether/transports/linux_service.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <signal.h>
using namespace aether::core;
using namespace aether::transports;
namespace
{
constexpr std::uint32_t rpc_contract = 0xf0000001U, notification_contract = 0xe0000002U;
constexpr std::uint64_t timeout_ns = 5000000000ULL;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "service failure line=%d pid=%d errno=%d\n", line, ::getpid(), errno);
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
void tick(std::uint64_t deadline)
{
    CHECK(now() < deadline);
    CHECK(::poll(nullptr, 0, 1) == 0);
}
void write_byte(int fd, char byte)
{
    CHECK(::write(fd, &byte, 1) == 1);
}
void client(const char* name, int commands, int reports)
{
    ::alarm(20);
    ipc_connection connection;
    const auto deadline = now() + timeout_ns;
    CHECK(connection.start_connect(name, 1, {}, deadline) == ipc_status::pending);
    while (connection.state() != ipc_state::ready)
    {
        const auto status = connection.progress(now());
        CHECK(status == ipc_status::ok || status == ipc_status::pending);
        tick(deadline);
    }
    pending_request entries[2];
    rpc_tracker tracker(connection.sender(), entries);
    request_key keys[2]{};
    unsigned submitted = 0, completed = 0;
    write_byte(reports, 'c');
    for (;;)
    {
        char command{};
        const auto count = ::read(commands, &command, 1);
        if (count < 0 && (errno == EAGAIN || errno == EINTR))
        {
            tick(deadline);
            continue;
        }
        CHECK(count == 1);
        if (command == 'r')
        {
            const auto value = static_cast<std::uint8_t>(submitted + 1);
            const auto request = tracker.submit(rpc_contract, {&value, 1});
            CHECK(request.status == rpc_status::ok && submitted < 2);
            keys[submitted++] = request.key;
            write_byte(reports, 's');
        }
        else if (command == 'd' || command == 'n' || command == 'q')
        {
            for (;;)
            {
                const auto wake = connection.consume_wake();
                CHECK(wake == ipc_status::ok || wake == ipc_status::pending);
                std::uint8_t bytes[64]{};
                const auto received = connection.receive(bytes);
                if (received.status == shared_status::empty)
                {
                    tick(deadline);
                    continue;
                }
                if (command == 'q')
                {
                    CHECK(received.status == shared_status::closed);
                    connection.close();
                    write_byte(reports, 'q');
                    return;
                }
                CHECK(received.status == shared_status::ok);
                if (command == 'n')
                    CHECK(received.contract_id == notification_contract && received.size == 1 &&
                          bytes[0] == 91);
                else
                {
                    CHECK(received.contract_id == rpc_contract);
                    CHECK(tracker.accept_response(received.contract_id, {bytes, received.size}) ==
                          rpc_status::ok);
                    std::uint8_t output{};
                    const auto done = tracker.take(keys[completed], {&output, 1});
                    CHECK(done.status == rpc_status::ok && done.remote_status == 42 &&
                          output == completed + 1);
                    ++completed;
                }
                CHECK(connection.notify_peer() == ipc_status::ok);
                write_byte(reports, command);
                break;
            }
        }
        else if (command == 'x')
        {
            connection.close();
            write_byte(reports, 'x');
            return;
        }
        else
            CHECK(false);
    }
}
struct process
{
    pid_t pid{-1};
    int commands{-1}, reports{-1};
    process(const char* name)
    {
        int input[2], output[2];
        CHECK(::pipe2(input, O_NONBLOCK | O_CLOEXEC) == 0 &&
              ::pipe2(output, O_NONBLOCK | O_CLOEXEC) == 0);
        pid = ::fork();
        CHECK(pid >= 0);
        if (pid == 0)
        {
            ::close(input[1]);
            ::close(output[0]);
            char first[24]{}, second[24]{};
            std::snprintf(first, sizeof(first), "%d", input[0]);
            std::snprintf(second, sizeof(second), "%d", output[1]);
            CHECK(::fcntl(input[0], F_SETFD, 0) == 0 && ::fcntl(output[1], F_SETFD, 0) == 0);
            ::execl("/proc/self/exe", "aether_linux_service_tests", "--client", name, first, second,
                    nullptr);
            ::_exit(127);
        }
        ::close(input[0]);
        ::close(output[1]);
        commands = input[1];
        reports = output[0];
    }
    ~process()
    {
        if (pid > 0)
        {
            (void)::kill(pid, SIGKILL);
            (void)::waitpid(pid, nullptr, 0);
        }
        if (commands >= 0)
            ::close(commands);
        if (reports >= 0)
            ::close(reports);
    }
    void join()
    {
        int status{};
        CHECK(::waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        pid = -1;
    }
};
struct handler_state
{
    unsigned calls{};
};
service_reply handle(void* context, service_peer peer, std::uint32_t contract,
                     std::span<const std::uint8_t> input, std::span<std::uint8_t> output) noexcept
{
    auto& state = *static_cast<handler_state*>(context);
    ++state.calls;
    CHECK(peer.identity.uid == ::geteuid() && contract == rpc_contract && input.size() == 1 &&
          !output.empty());
    output[0] = input[0];
    return {dispatch_status::ok, 42, 1};
}
void drive(linux_service& service)
{
    const auto result = service.progress(now(), 2, 2);
    CHECK(result.status == service_status::ok || result.status == service_status::stopped);
    CHECK(result.sessions <= 2 && result.requests <= 2);
}
void wait_report(linux_service& service, process& child, char expected)
{
    const auto deadline = now() + timeout_ns;
    for (;;)
    {
        drive(service);
        char value{};
        const auto result = ::read(child.reports, &value, 1);
        if (result == 1)
        {
            CHECK(value == expected);
            return;
        }
        CHECK(result < 0 && (errno == EAGAIN || errno == EINTR));
        tick(deadline);
    }
}
void fairness_test()
{
    service_slot slots[2];
    std::size_t calls[2]{};
    const std::uint32_t requests[]{rpc_contract};
    const service_handler handler{calls, [](void* context, service_peer peer, std::uint32_t,
                                            std::span<const std::uint8_t>,
                                            std::span<std::uint8_t>) noexcept
                                  {
                                      CHECK(peer.slot < 2);
                                      ++static_cast<std::size_t*>(context)[peer.slot];
                                      return service_reply{};
                                  }};
    linux_service service(slots, requests, {}, handler, {2, 8, timeout_ns});
    char name[80]{};
    std::snprintf(name, sizeof(name), "aether-service-fair-%d", ::getpid());
    CHECK(service.start(name, 901) == service_status::ok);
    ipc_connection clients[2];
    const auto deadline = now() + timeout_ns;
    for (auto& connection : clients)
        CHECK(connection.start_connect(name, 8, {}, deadline) == ipc_status::pending);
    while (clients[0].state() != ipc_state::ready || clients[1].state() != ipc_state::ready ||
           service.session(0).state != ipc_state::ready ||
           service.session(1).state != ipc_state::ready)
    {
        CHECK(service.progress(now(), 2, 0).status == service_status::ok);
        for (auto& connection : clients)
        {
            const auto status = connection.progress(now());
            CHECK(status == ipc_status::ok || status == ipc_status::pending);
        }
        tick(deadline);
    }
    pending_request pending[2][4];
    rpc_tracker first(clients[0].sender(), pending[0]);
    rpc_tracker second(clients[1].sender(), pending[1]);
    for (unsigned i = 0; i < 4; ++i)
    {
        CHECK(first.submit(rpc_contract, {}).status == rpc_status::ok);
        CHECK(second.submit(rpc_contract, {}).status == rpc_status::ok);
    }
    for (unsigned i = 0; i < 4; ++i)
    {
        const auto progressed = service.progress(now(), 2, 1);
        CHECK(progressed.status == service_status::ok && progressed.sessions == 2 &&
              progressed.requests == 1);
    }
    // Both clients still have backlog: full scans cannot favor one indefinitely.
    CHECK(calls[0] == 2 && calls[1] == 2);
    for (unsigned i = 0; i < 4; ++i)
        CHECK(service.progress(now(), 2, 1).requests == 1);
    CHECK(calls[0] == 4 && calls[1] == 4);
    CHECK(service.counts().responses_sent == 8);
    const auto stop_now = now();
    CHECK(service.stop(stop_now, stop_now) == service_status::ok);
    CHECK(service.progress(stop_now, 2, 0).status == service_status::ok);
    CHECK(service.stopped());
}
void tests()
{
    handler_state state;
    service_slot slots[2];
    const std::uint32_t requests[]{rpc_contract}, notifications[]{notification_contract};
    linux_service service(slots, requests, notifications, {&state, handle},
                          {1, 1, timeout_ns, true, static_cast<std::uint32_t>(::geteuid()), {}});
    char name[80]{};
    std::snprintf(name, sizeof(name), "aether-service-%d", ::getpid());
    CHECK(service.start(name, 101) == service_status::ok);
    process fast(name);
    wait_report(service, fast, 'c');
    process slow(name);
    for (unsigned i = 0; i < 10; ++i)
    {
        drive(service);
        tick(now() + timeout_ns);
    }
    CHECK(service.active_clients() == 1);
    char no_report{};
    CHECK(::read(slow.reports, &no_report, 1) < 0 && errno == EAGAIN);
    CHECK(service.set_max_clients(2) == service_status::ok);
    wait_report(service, slow, 'c');
    write_byte(fast.commands, 'r');
    wait_report(service, fast, 's');
    const auto deadline = now() + timeout_ns;
    while (service.counts().responses_sent < 1)
    {
        drive(service);
        tick(deadline);
    }
    write_byte(fast.commands, 'r');
    wait_report(service, fast, 's');
    while (state.calls < 2)
    {
        drive(service);
        tick(deadline);
    }
    for (unsigned i = 0; i < 10; ++i)
        drive(service);
    CHECK(state.calls == 2 && service.counts().responses_sent == 1 &&
          service.counts().response_backpressure > 0);
    broadcast_delivery deliveries[2];
    const std::uint8_t value = 91;
    CHECK(service.broadcast(notification_contract, {&value, 1}, {}).status ==
          service_status::insufficient_results);
    auto sent = service.broadcast(notification_contract, {&value, 1}, deliveries);
    CHECK(sent.status == service_status::ok && sent.matched == 2 && sent.delivered == 1 &&
          sent.rejected == 1);
    sent = service.broadcast(notification_contract, {&value, 1}, deliveries);
    CHECK(sent.delivered == 0 && sent.rejected == 2);
    write_byte(fast.commands, 'd');
    wait_report(service, fast, 'd');
    write_byte(fast.commands, 'd');
    wait_report(service, fast, 'd');
    CHECK(service.counts().responses_sent == 2 && state.calls == 2);
    sent = service.broadcast(notification_contract, {&value, 1}, deliveries);
    CHECK(sent.delivered == 1 && sent.rejected == 1);
    write_byte(fast.commands, 'n');
    wait_report(service, fast, 'n');
    write_byte(slow.commands, 'n');
    wait_report(service, slow, 'n');
    write_byte(slow.commands, 'x');
    wait_report(service, slow, 'x');
    slow.join();
    while (service.active_clients() != 1)
    {
        drive(service);
        tick(deadline);
    }
    CHECK(service.stop(now(), now() + timeout_ns) == service_status::ok);
    CHECK(service.listener_handle() == -1 &&
          service.broadcast(notification_contract, {&value, 1}, deliveries).status ==
              service_status::stopped);
    write_byte(fast.commands, 'q');
    wait_report(service, fast, 'q');
    fast.join();
    while (!service.stopped())
    {
        drive(service);
        tick(deadline);
    }
    CHECK(service.counts().accepted == 2 && service.counts().disconnected == 2 &&
          service.counts().responses_abandoned == 0 && service.counts().forced_closes == 0);
    CHECK(service.start(name, 102) == service_status::invalid_argument);
    CHECK(service.start(name, 103) == service_status::ok);
    process idle(name);
    wait_report(service, idle, 'c');
    const auto instant = now();
    CHECK(service.stop(instant, instant) == service_status::ok);
    drive(service);
    CHECK(service.stopped() && service.counts().forced_closes == 1);
    write_byte(idle.commands, 'x');
    wait_report(service, idle, 'x');
    idle.join();
    // Stop while the second handler result is retained behind a full response lane.
    CHECK(service.start(name, 104) == service_status::ok);
    process draining(name);
    wait_report(service, draining, 'c');
    write_byte(draining.commands, 'r');
    wait_report(service, draining, 's');
    while (service.counts().responses_sent < 3)
    {
        drive(service);
        tick(deadline);
    }
    write_byte(draining.commands, 'r');
    wait_report(service, draining, 's');
    while (state.calls < 4)
    {
        drive(service);
        tick(deadline);
    }
    CHECK(service.counts().responses_sent == 3);
    CHECK(service.stop(now(), now() + timeout_ns) == service_status::ok);
    write_byte(draining.commands, 'd');
    wait_report(service, draining, 'd');
    write_byte(draining.commands, 'd');
    wait_report(service, draining, 'd');
    write_byte(draining.commands, 'q');
    wait_report(service, draining, 'q');
    draining.join();
    while (!service.stopped())
    {
        drive(service);
        tick(deadline);
    }
    CHECK(state.calls == 4 && service.counts().responses_sent == 4 &&
          service.counts().responses_abandoned == 0);
    service_slot denied_slot[1];
    linux_service denied(denied_slot, requests, notifications, {&state, handle},
                         {1, 1, timeout_ns, true, static_cast<std::uint32_t>(::geteuid() + 1), {}});
    CHECK(denied.start(name, 200) == service_status::ok);
    ipc_connection rejected;
    CHECK(rejected.start_connect(name, 1, {}, now() + timeout_ns) == ipc_status::pending);
    while (denied.counts().handshake_rejected == 0)
    {
        const auto status = rejected.progress(now());
        CHECK(status == ipc_status::pending || status == ipc_status::ok);
        drive(denied);
        tick(deadline);
    }
    CHECK(denied.active_clients() == 0);
    rejected.close();
    const auto stop_now = now();
    CHECK(denied.stop(stop_now, stop_now) == service_status::ok);
    drive(denied);
    CHECK(denied.stopped());
    service_slot invalid_slots[1];
    linux_service invalid(invalid_slots, requests, requests, {&state, handle}, {1});
    CHECK(invalid.start(name, 1) == service_status::invalid_argument);
    std::puts("Linux service: two real clients, maxclients, full response retention, partial "
              "broadcast, disconnect, graceful/deadline stop and UID rejection passed");
}
} // namespace
int main(int argc, char** argv)
{
    if (argc == 5 && std::strcmp(argv[1], "--client") == 0)
    {
        client(argv[2], std::atoi(argv[3]), std::atoi(argv[4]));
        return 0;
    }
    ::alarm(25);
    fairness_test();
    tests();
}

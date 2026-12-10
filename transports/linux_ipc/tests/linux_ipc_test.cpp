// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"
#include "aether/transports/linux_ipc.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <signal.h>

namespace
{
using namespace aether::transports;
using namespace aether::core;
constexpr std::uint64_t k_timeout = 5000000000ULL;
constexpr std::uint32_t k_requests = 1000;
constexpr std::uint32_t k_batch = 8;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "linux IPC assertion line %d pid %d errno %d\n", line, ::getpid(),
                     errno);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)
std::uint64_t now()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}
void wait_native(ipc_connection& connection)
{
    pollfd descriptors[2]{{connection.control_handle(), connection.control_events(), 0},
                          {connection.wake_handle(), POLLIN, 0}};
    CHECK(::poll(descriptors, 2, 10) >= 0);
}
std::size_t entries(const char* directory)
{
    DIR* handle = ::opendir(directory);
    CHECK(handle != nullptr);
    std::size_t count = 0;
    while (const auto* entry = ::readdir(handle))
    {
        if (entry->d_name[0] != '.')
        {
            ++count;
        }
    }
    CHECK(::closedir(handle) == 0);
    return count;
}
void finish_client(ipc_connection& connection, const char* name)
{
    CHECK(connection.start_connect(name, 8, {}, now() + k_timeout) == ipc_status::pending);
    while (connection.state() != ipc_state::ready)
    {
        const auto status = connection.progress(now());
        CHECK(status == ipc_status::pending || status == ipc_status::ok);
        if (status != ipc_status::ok)
        {
            wait_native(connection);
        }
    }
    CHECK(entries("/proc/self/task") == 1);
    CHECK((::fcntl(connection.control_handle(), F_GETFD) & FD_CLOEXEC) != 0);
    CHECK((::fcntl(connection.wake_handle(), F_GETFD) & FD_CLOEXEC) != 0);
}
void accept_ready(ipc_listener& listener, ipc_connection& server, std::uint64_t generation)
{
    const auto deadline = now() + k_timeout;
    while (server.state() == ipc_state::closed)
    {
        CHECK(now() < deadline);
        CHECK(listener.accept(server, {k_batch, generation}, {}, deadline) == ipc_status::pending);
        if (server.state() == ipc_state::closed)
        {
            pollfd descriptor{listener.native_handle(), POLLIN, 0};
            CHECK(::poll(&descriptor, 1, 10) >= 0);
        }
    }
    while (server.state() != ipc_state::ready)
    {
        const auto status = server.progress(now());
        CHECK(status == ipc_status::pending || status == ipc_status::ok);
        if (status != ipc_status::ok)
        {
            wait_native(server);
        }
    }
}
void pair(ipc_listener& listener, ipc_connection& server, ipc_connection& client, const char* name,
          std::uint64_t generation = 19, std::uint32_t capacity = 1)
{
    CHECK(listener.open(name) == ipc_status::ok);
    const auto deadline = now() + k_timeout;
    CHECK(client.start_connect(name, 8, {}, deadline) == ipc_status::pending);
    while (client.state() != ipc_state::ready || server.state() != ipc_state::ready)
    {
        CHECK(now() < deadline);
        if (client.state() != ipc_state::ready)
        {
            const auto status = client.progress(now());
            CHECK(status == ipc_status::pending || status == ipc_status::ok);
        }
        if (server.state() == ipc_state::closed)
        {
            CHECK(listener.accept(server, {capacity, generation}, {}, deadline) ==
                  ipc_status::pending);
        }
        if (server.state() != ipc_state::closed && server.state() != ipc_state::ready)
        {
            const auto status = server.progress(now());
            CHECK(status == ipc_status::pending || status == ipc_status::ok);
        }
    }
}
void lifecycle(const char* name)
{
    const auto descriptors = entries("/proc/self/fd");
    ipc_listener listener;
    ipc_connection server;
    ipc_connection client;
    pair(listener, server, client, name);
    CHECK(client.peer().uid == ::geteuid() && client.peer().pid == ::getpid());
    CHECK(server.peer().pid == ::getpid());
    CHECK(client.generation() == 19 && server.generation() == 19);
    CHECK(client.consume_wake() == ipc_status::pending);
    std::uint8_t value = 37;
    CHECK(client.send(7, {&value, 1}).publication == shared_status::ok);
    CHECK(client.send(8, {&value, 1}).publication == shared_status::full);
    pollfd descriptor{server.wake_handle(), POLLIN, 0};
    CHECK(::poll(&descriptor, 1, 0) == 1 && (descriptor.revents & POLLIN));
    CHECK(server.consume_wake() == ipc_status::ok);
    CHECK(server.receive({}).status == shared_status::insufficient_capacity);
    std::uint8_t output = 0;
    const auto received = server.receive({&output, 1});
    CHECK(received.status == shared_status::ok && received.contract_id == 7 && output == value);
    CHECK(server.receive({&output, 1}).status == shared_status::empty);
    CHECK(server.notify_peer() == ipc_status::ok);
    CHECK(client.consume_wake() == ipc_status::ok);
    // Clearing the previous wake before a later publication must preserve readiness.
    for (unsigned i = 0; i < 1000; ++i)
    {
        CHECK(server.consume_wake() == ipc_status::pending);
        CHECK(client.send(i, {&value, 1}).publication == shared_status::ok);
        descriptor.revents = 0;
        CHECK(::poll(&descriptor, 1, 0) == 1);
        CHECK(server.consume_wake() == ipc_status::ok);
        CHECK(server.receive({&output, 1}).status == shared_status::ok);
        CHECK(server.receive({&output, 1}).status == shared_status::empty);
    }
    // Saturated eventfd is already readable; a committed send still succeeds.
    const std::uint64_t saturated = UINT64_MAX - 1;
    CHECK(::write(server.wake_handle(), &saturated, sizeof(saturated)) == sizeof(saturated));
    const auto saturated_send = client.send(11, {&value, 1});
    CHECK(saturated_send.publication == shared_status::ok &&
          saturated_send.notification == ipc_status::ok);
    CHECK(client.shutdown_send().publication == shared_status::ok);
    CHECK(client.send(12, {&value, 1}).publication == shared_status::closed);
    CHECK(server.consume_wake() == ipc_status::ok);
    CHECK(server.receive({&output, 1}).status == shared_status::ok);
    CHECK(server.receive({&output, 1}).status == shared_status::closed);
    client.close();
    CHECK(server.progress(now()) == ipc_status::peer_closed);
    CHECK(server.receive({&output, 1}).status == shared_status::closed);
    CHECK(server.generation() == 0);
    server.close();
    server.close();
    listener.close();
    CHECK(entries("/proc/self/fd") == descriptors);
    CHECK(listener.open(name) == ipc_status::ok); // Abstract name released by close.
    listener.close();
}
bool deny(void* context, peer_identity peer) noexcept
{
    ++*static_cast<unsigned*>(context);
    return peer.pid == 0;
}
void batched_wakes(const char* name)
{
    ipc_listener listener;
    ipc_connection server;
    ipc_connection client;
    pair(listener, server, client, name, 29, 8);
    for (unsigned round = 0; round < 2; ++round)
    {
        CHECK(server.consume_wake() == ipc_status::pending);
        for (std::uint8_t value = 0; value < 8; ++value)
        {
            if (value % 2 == 0)
            {
                CHECK(client.send_unnotified(value, {&value, 1}) == shared_status::ok);
            }
            else
            {
                CHECK(client.sender(ipc_wake_mode::caller_managed).send(29, value, {&value, 1}) ==
                      error::ok);
            }
        }
        CHECK(client.send_unnotified(99, {}) == shared_status::full);
        pollfd descriptor{server.wake_handle(), POLLIN, 0};
        CHECK(::poll(&descriptor, 1, 0) == 0); // Unnotified publication made no wake syscall.
        CHECK(client.notify_peer() == ipc_status::ok); // Wake even after full/partial-batch exit.
        CHECK(::poll(&descriptor, 1, 0) == 1);
        std::uint64_t wakes = 0;
        // Same caller's instrumented equivalent of consume_wake, before draining.
        CHECK(::read(server.wake_handle(), &wakes, sizeof(wakes)) == sizeof(wakes) && wakes == 1);
        for (std::uint8_t expected = 0; expected < 8; ++expected)
        {
            std::uint8_t value = 0;
            const auto message = server.receive({&value, 1});
            CHECK(message.status == shared_status::ok && value == expected &&
                  message.contract_id == expected);
        }
        CHECK(server.receive({}).status == shared_status::empty);
        CHECK(server.notify_peer() == ipc_status::ok);
        CHECK(client.consume_wake() == ipc_status::ok);
    }
}
void rejection(const char* name)
{
    const auto baseline = entries("/proc/self/fd");
    ipc_listener listener;
    ipc_connection server;
    ipc_connection client;
    CHECK(listener.open(name) == ipc_status::ok);
    CHECK(client.start_connect(name, 3, {}, now() + k_timeout) == ipc_status::invalid_argument);
    CHECK(listener.accept(server, {3, 1}, {}, now() + k_timeout) == ipc_status::invalid_argument);
    CHECK(server.control_handle() == -1);
    CHECK(listener.accept(server, {1, 1}, {}, now() + k_timeout) == ipc_status::pending);
    CHECK(server.state() == ipc_state::closed);
    unsigned denied = 0;
    CHECK(client.start_connect(name, 1, {}, now() + k_timeout) == ipc_status::pending);
    CHECK(client.progress(now()) == ipc_status::pending);
    CHECK(listener.accept(server, {1, 3}, {&denied, deny}, now() + k_timeout) ==
          ipc_status::permission_denied);
    CHECK(denied == 1 && server.state() == ipc_state::closed);
    CHECK(client.progress(now()) == ipc_status::peer_closed);
    CHECK(client.state() == ipc_state::closed);
    const auto deadline = now() + k_timeout;
    CHECK(client.start_connect(name, 1, {&denied, deny}, deadline) == ipc_status::pending);
    CHECK(client.progress(now()) == ipc_status::permission_denied);
    CHECK(denied == 2);
    // Close/reopen discards the rejected pending connection.
    listener.close();
    CHECK(listener.open(name) == ipc_status::ok);
    CHECK(client.start_connect(name, 1, {}, deadline) == ipc_status::pending);
    CHECK(client.progress(now()) == ipc_status::pending);
    CHECK(client.progress(deadline) == ipc_status::timed_out);
    CHECK(client.state() == ipc_state::closed && client.control_handle() == -1);
    listener.close();
    CHECK(entries("/proc/self/fd") == baseline);
    // An oversized offer is rejected before mapping, with all received fds closed.
    CHECK(listener.open(name) == ipc_status::ok);
    CHECK(client.start_connect(name, 1, {}, now() + k_timeout) == ipc_status::pending);
    CHECK(client.progress(now()) == ipc_status::pending);
    CHECK(listener.accept(server, {2, 5}, {}, now() + k_timeout) == ipc_status::pending);
    CHECK(server.progress(now()) == ipc_status::pending);
    CHECK(client.progress(now()) == ipc_status::protocol_error);
    server.close();
    listener.close();
    CHECK(entries("/proc/self/fd") == baseline);
}
void backlog_retry(const char* name)
{
    const auto baseline = entries("/proc/self/fd");
    ipc_listener listener;
    CHECK(listener.open(name, 1) == ipc_status::ok);
    ipc_connection clients[8];
    ipc_connection accepted;
    const auto deadline = now() + k_timeout;
    ipc_connection* retry = nullptr;
    for (auto& client : clients)
    {
        CHECK(client.start_connect(name, 1, {}, deadline) == ipc_status::pending);
        CHECK(client.progress(now()) == ipc_status::pending);
        if (client.state() == ipc_state::connecting)
        {
            CHECK(client.control_events() == 0);
            retry = &client;
        }
    }
    CHECK(retry != nullptr);
    CHECK(listener.accept(accepted, {1, 9}, {}, deadline) == ipc_status::pending);
    CHECK(accepted.state() == ipc_state::offer_pending);
    CHECK(retry->progress(now()) == ipc_status::pending);
    CHECK(retry->state() == ipc_state::offer_wait);
    accepted.close();
    for (auto& client : clients)
    {
        client.close();
    }
    listener.close();
    CHECK(entries("/proc/self/fd") == baseline);
}
void malformed_offers(const char* name)
{
    const auto baseline = entries("/proc/self/fd");
    for (const std::size_t fd_count : {0U, 3U, 12U})
    {
        ipc_listener listener;
        ipc_connection server;
        ipc_connection client;
        CHECK(listener.open(name) == ipc_status::ok);
        const auto deadline = now() + k_timeout;
        CHECK(client.start_connect(name, 1, {}, deadline) == ipc_status::pending);
        CHECK(client.progress(now()) == ipc_status::pending);
        CHECK(listener.accept(server, {1, 9}, {}, deadline) == ipc_status::pending);
        // Deliberately malformed peer fixture; no dependency internals are used.
        std::uint8_t offer[24]{'A', 'I', 'P', '2', 1, 0, 0, 0, 1};
        offer[16] = 9;
        iovec vector{offer, sizeof(offer)};
        alignas(cmsghdr) std::byte control[CMSG_SPACE(12 * sizeof(int))]{};
        msghdr message{};
        message.msg_iov = &vector;
        message.msg_iovlen = 1;
        const int event = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        CHECK(event >= 0);
        int descriptors[12]{};
        for (auto& descriptor : descriptors)
        {
            descriptor = event;
        }
        if (fd_count != 0)
        {
            message.msg_control = control;
            message.msg_controllen = CMSG_SPACE(fd_count * sizeof(int));
            auto* header = CMSG_FIRSTHDR(&message);
            header->cmsg_level = SOL_SOCKET;
            header->cmsg_type = SCM_RIGHTS;
            header->cmsg_len = CMSG_LEN(fd_count * sizeof(int));
            std::memcpy(CMSG_DATA(header), descriptors, fd_count * sizeof(int));
        }
        CHECK(::sendmsg(server.control_handle(), &message, MSG_NOSIGNAL) == sizeof(offer));
        CHECK(client.progress(now()) == ipc_status::protocol_error);
        CHECK(client.state() == ipc_state::closed && client.wake_handle() == -1);
        CHECK(::close(event) == 0);
        server.close();
        listener.close();
        CHECK(entries("/proc/self/fd") == baseline);
    }
}
int client_mode(const char* name, const char* mode)
{
    ipc_connection connection;
    finish_client(connection, name);
    if (std::strcmp(mode, "crash") == 0)
    {
        const std::uint8_t value = 91;
        CHECK(connection.send(77, {&value, 1}).publication == shared_status::ok);
        for (;;)
        {
            ::pause();
        }
    }
    pending_request storage[k_batch];
    rpc_tracker tracker(connection.sender(ipc_wake_mode::caller_managed), storage);
    for (std::uint32_t sequence = 0; sequence < k_requests; sequence += k_batch)
    {
        request_key keys[k_batch]{};
        for (std::uint32_t i = 0; i < k_batch; ++i)
        {
            const auto byte = static_cast<std::uint8_t>(sequence + i);
            const auto request =
                tracker.submit(sequence + i, {&byte, 1}, {true, now() + k_timeout});
            CHECK(request.status == rpc_status::ok);
            keys[i] = request.key;
        }
        CHECK(tracker.submit(sequence, {}).status == rpc_status::full);
        CHECK(connection.notify_peer() == ipc_status::ok); // Exactly one request-batch wake.
        const auto deadline = now() + k_timeout;
        std::uint32_t received = 0;
        while (received < k_batch)
        {
            CHECK(now() < deadline);
            const auto wake = connection.consume_wake();
            CHECK(wake == ipc_status::ok || wake == ipc_status::pending);
            while (received < k_batch)
            {
                std::uint8_t frame[64]{};
                const auto result = connection.receive(frame);
                if (result.status == shared_status::empty)
                {
                    break;
                }
                CHECK(result.status == shared_status::ok);
                CHECK(tracker.accept_response(result.contract_id, {frame, result.size}) ==
                      rpc_status::ok);
                ++received;
            }
            if (received < k_batch)
            {
                CHECK(connection.progress(now()) == ipc_status::ok);
                wait_native(connection);
            }
        }
        for (std::uint32_t i = 0; i < k_batch; ++i)
        {
            std::uint8_t output = 0;
            const auto completion = tracker.take(keys[i], {&output, 1});
            CHECK(completion.status == rpc_status::ok && completion.state == rpc_state::responded);
            CHECK(completion.remote_status == 42 &&
                  output == static_cast<std::uint8_t>(sequence + i));
        }
    }
    CHECK(connection.shutdown_send().publication == shared_status::ok);
    const auto deadline = now() + k_timeout;
    for (;;)
    {
        CHECK(now() < deadline);
        const auto wake = connection.consume_wake();
        CHECK(wake == ipc_status::ok || wake == ipc_status::pending);
        const auto result = connection.receive({});
        if (result.status == shared_status::closed)
        {
            break;
        }
        CHECK(result.status == shared_status::empty);
        wait_native(connection);
    }
    CHECK(entries("/proc/self/task") == 1);
    return 0;
}
pid_t spawn(const char* name, const char* mode)
{
    const auto process = ::fork();
    CHECK(process >= 0);
    if (process == 0)
    {
        ::execl("/proc/self/exe", "aether_linux_ipc_tests", "--client", name, mode, nullptr);
        ::_exit(127);
    }
    return process;
}
void processes(const char* name)
{
    const auto descriptors = entries("/proc/self/fd");
    ipc_listener listener;
    ipc_connection server;
    CHECK(listener.open(name) == ipc_status::ok);
    auto child = spawn(name, "crash");
    accept_ready(listener, server, 101);
    CHECK(server.peer().pid == child);
    const auto old_sender = server.sender();
    pollfd wake{server.wake_handle(), POLLIN, 0};
    CHECK(::poll(&wake, 1, 5000) == 1);
    CHECK(::kill(child, SIGKILL) == 0);
    int result = 0;
    CHECK(::waitpid(child, &result, 0) == child && WIFSIGNALED(result));
    CHECK(server.progress(now()) == ipc_status::peer_closed);
    std::uint8_t byte = 0;
    const auto received = server.receive({&byte, 1});
    CHECK(received.status == shared_status::ok && received.contract_id == 77 && byte == 91);
    CHECK(server.receive({&byte, 1}).status ==
          shared_status::empty); // Crash is not graceful producer shutdown.
    CHECK(server.send(1, {}).publication == shared_status::closed);
    server.close();
    for (std::uint64_t round = 0; round < 2; ++round)
    {
        child = spawn(name, "rpc");
        accept_ready(listener, server, 102 + round);
        CHECK(server.peer().pid == child);
        CHECK(old_sender.send(101, 1, {}) == error::stale_generation);
        std::uint32_t requests = 0;
        const auto deadline = now() + k_timeout;
        while (requests < k_requests)
        {
            CHECK(now() < deadline);
            const auto notified = server.consume_wake();
            CHECK(notified == ipc_status::ok || notified == ipc_status::pending);
            while (requests < k_requests)
            {
                std::uint8_t frame[64]{};
                const auto incoming = server.receive(frame);
                if (incoming.status == shared_status::empty)
                {
                    break;
                }
                CHECK(incoming.status == shared_status::ok && incoming.contract_id == requests);
                const auto request = decode_request({frame, incoming.size});
                CHECK(request.status == rpc_status::ok && request.payload.size() == 1);
                CHECK(request.key.generation == 102 + round);
                CHECK(send_response(server.sender(ipc_wake_mode::caller_managed),
                                    server.generation(), incoming.contract_id, request.key, 42,
                                    request.payload) == error::ok);
                ++requests;
                if (requests % k_batch == 0)
                {
                    CHECK(server.notify_peer() == ipc_status::ok); // One response-batch wake.
                }
            }
            if (requests < k_requests)
            {
                CHECK(server.progress(now()) == ipc_status::ok);
                wait_native(server);
            }
        }
        CHECK(server.shutdown_send().publication == shared_status::ok);
        // A final receive remains valid even when the child closes its control socket.
        for (;;)
        {
            CHECK(now() < deadline);
            const auto status = server.receive({}).status;
            if (status == shared_status::closed)
            {
                break;
            }
            CHECK(status == shared_status::empty);
            wait_native(server);
        }
        CHECK(::waitpid(child, &result, 0) == child && WIFEXITED(result) &&
              WEXITSTATUS(result) == 0);
        CHECK(server.progress(now()) == ipc_status::peer_closed);
        server.close();
    }
    listener.close();
    CHECK(entries("/proc/self/task") == 1);
    CHECK(entries("/proc/self/fd") == descriptors);
}
} // namespace
int main(int argc, char** argv)
{
    if (argc == 4 && std::strcmp(argv[1], "--client") == 0)
    {
        return client_mode(argv[2], argv[3]);
    }
    char name[80]{};
    std::snprintf(name, sizeof(name), "aether-linux-ipc-test-%d", ::getpid());
    lifecycle(name);
    batched_wakes(name);
    rejection(name);
    backlog_retry(name);
    malformed_offers(name);
    processes(name);
    rusage parent{};
    rusage children{};
    CHECK(::getrusage(RUSAGE_SELF, &parent) == 0);
    CHECK(::getrusage(RUSAGE_CHILDREN, &children) == 0);
    std::printf("context switches (entire fixture): parent voluntary=%ld involuntary=%ld; children "
                "voluntary=%ld involuntary=%ld\n",
                parent.ru_nvcsw, parent.ru_nivcsw, children.ru_nvcsw, children.ru_nivcsw);
    std::puts("AETHER LINUX IPC PASS: 2000 async RPCs in batches of 8, peer kill, reconnect, "
              "bounded queues, "
              "native wakes, fd cleanup, one thread/process");
    return 0;
}

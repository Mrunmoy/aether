// SPDX-License-Identifier: MIT
#include "aether/core/rpc.hpp"
#include "aether/transports/hosted_ipc.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#if defined(_WIN32)
#include <cwchar>
#include <winternl.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <signal.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

namespace
{
using namespace aether::transports;
using namespace aether::core;
constexpr std::uint64_t k_timeout = 5000000000ULL;
constexpr std::uint32_t k_batch = 8;
constexpr std::uint32_t k_requests = 128;
void check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "hosted IPC assertion line %d\n", line);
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
unsigned pid()
{
#if defined(_WIN32)
    return ::GetCurrentProcessId();
#else
    return static_cast<unsigned>(::getpid());
#endif
}
void wait_native(hosted_connection& connection)
{
    const auto control = connection.control();
    const auto wake = connection.wake();
#if defined(_WIN32)
    HANDLE handles[2]{};
    DWORD count = 0;
    if (control.handle != -1)
    {
        handles[count++] = reinterpret_cast<HANDLE>(control.handle);
    }
    if (wake.handle != -1 && wake.handle != control.handle)
    {
        handles[count++] = reinterpret_cast<HANDLE>(wake.handle);
    }
    if (count == 0)
    {
        ::Sleep(1);
    }
    else
    {
        CHECK(::WaitForMultipleObjects(count, handles, FALSE, 10) != WAIT_FAILED);
    }
#else
    pollfd descriptors[2]{};
    descriptors[0] = {
        static_cast<int>(control.handle),
        static_cast<short>(control.interest == hosted_interest::writable ? POLLOUT : POLLIN), 0};
    descriptors[1] = {wake.handle == control.handle ? -1 : static_cast<int>(wake.handle), POLLIN,
                      0};
    CHECK(::poll(descriptors, 2, 10) >= 0);
#endif
}
bool readable(hosted_readiness handle)
{
    CHECK(handle.handle != -1);
#if defined(_WIN32)
    return ::WaitForSingleObject(reinterpret_cast<HANDLE>(handle.handle), 0) == WAIT_OBJECT_0;
#else
    pollfd descriptor{static_cast<int>(handle.handle), POLLIN, 0};
    return ::poll(&descriptor, 1, 0) > 0;
#endif
}
void finish_close(hosted_connection& connection)
{
    const auto deadline = now() + k_timeout;
    auto status = connection.close();
    while (status == hosted_status::pending)
    {
        CHECK(now() < deadline);
        wait_native(connection);
        status = connection.progress(now());
    }
    CHECK(status == hosted_status::ok && connection.state() == hosted_state::closed);
}
void ready(hosted_connection& connection)
{
    while (connection.state() != hosted_state::ready)
    {
        const auto status = connection.progress(now());
        if (status != hosted_status::pending && status != hosted_status::ok)
        {
            std::fprintf(stderr, "setup status=%u native=%u\n", static_cast<unsigned>(status),
                         connection.native_error());
        }
        CHECK(status == hosted_status::pending || status == hosted_status::ok);
        if (status == hosted_status::pending)
        {
            wait_native(connection);
        }
    }
}
void pair(hosted_connection& server, hosted_connection& client, const char* name)
{
    const auto deadline = now() + k_timeout;
    CHECK(server.listen(name, {8, 19}, {}, deadline) == hosted_status::pending);
    CHECK(client.connect(name, 8, {}, deadline) == hosted_status::pending);
    while (server.state() != hosted_state::ready || client.state() != hosted_state::ready)
    {
        CHECK(now() < deadline);
        for (auto* connection : {&server, &client})
        {
            if (connection->state() == hosted_state::ready)
            {
                continue;
            }
            const auto before = connection->state();
            const auto status = connection->progress(now());
            if (status != hosted_status::pending && status != hosted_status::ok)
            {
                std::fprintf(stderr, "pair state=%u status=%u native=%u\n",
                             static_cast<unsigned>(before), static_cast<unsigned>(status),
                             connection->native_error());
            }
            CHECK(status == hosted_status::pending || status == hosted_status::ok);
        }
    }
}
std::size_t resources()
{
#if defined(_WIN32)
    DWORD count = 0;
    CHECK(::GetProcessHandleCount(::GetCurrentProcess(), &count));
    return count;
#else
    std::size_t count = 0;
    for (int descriptor = 0; descriptor < 1024; ++descriptor)
    {
        if (::fcntl(descriptor, F_GETFD) != -1)
        {
            ++count;
        }
    }
    return count;
#endif
}
#if defined(_WIN32)
bool known_handles[16384]{};
void capture_handles()
{
    for (std::size_t i = 1; i < 16384; ++i)
    {
        DWORD flags = 0;
        known_handles[i] = ::GetHandleInformation(reinterpret_cast<HANDLE>(i * 4), &flags) != 0;
    }
}
void diagnose_handles()
{
    using query_type = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    const auto query = reinterpret_cast<query_type>(
        ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "NtQueryObject"));
    for (std::size_t i = 1; i < 16384; ++i)
    {
        DWORD flags = 0;
        const auto handle = reinterpret_cast<HANDLE>(i * 4);
        if (!known_handles[i] && ::GetHandleInformation(handle, &flags))
        {
            alignas(void*) std::byte buffer[2048]{};
            ULONG size = 0;
            if (query != nullptr && query(handle, 2, buffer, sizeof(buffer), &size) >= 0)
            {
                const auto& type = *reinterpret_cast<UNICODE_STRING*>(buffer);
                std::fprintf(stderr, "added handle=%zu type=%.*ls\n", i * 4,
                             static_cast<int>(type.Length / sizeof(wchar_t)), type.Buffer);
            }
            if (query != nullptr && query(handle, 1, buffer, sizeof(buffer), &size) >= 0)
            {
                const auto& name = *reinterpret_cast<UNICODE_STRING*>(buffer);
                if (name.Buffer != nullptr)
                {
                    std::fprintf(stderr, "object=%.*ls\n",
                                 static_cast<int>(name.Length / sizeof(wchar_t)), name.Buffer);
                }
            }
        }
    }
}
#endif

void resources_restored(std::size_t baseline)
{
    auto current = resources();
#if defined(_WIN32)
    // Closing cancelled OVERLAPPED operations can leave transient kernel
    // handle accounting. Require eventual exact restoration, never a tolerance.
    const auto deadline = now() + k_timeout;
    while (current != baseline && now() < deadline)
    {
        ::Sleep(1);
        current = resources();
    }
#endif
    std::fprintf(stderr, "resource accounting baseline=%zu final=%zu\n", baseline, current);
#if defined(_WIN32)
    if (current != baseline)
    {
        diagnose_handles();
    }
#endif
    CHECK(current == baseline);
}

void lifecycle(const char* name)
{
    hosted_connection server;
    hosted_connection client;
    pair(server, client, name);
    CHECK(server.peer().process_id == pid() || server.peer().process_id == 0);
    for (unsigned round = 0; round < 2; ++round)
    {
        const auto cleared = server.consume_wake();
        CHECK(cleared == hosted_status::ok || cleared == hosted_status::pending);
        CHECK(!readable(server.wake()));
        for (std::uint8_t value = 0; value < 8; ++value)
        {
            CHECK(client.sender(hosted_wake::caller_managed).send(19, value, {&value, 1}) ==
                  error::ok);
        }
        CHECK(client.send_unnotified(9, {}) == shared_status::full);
        CHECK(!readable(server.wake()));
        CHECK(client.notify_peer() == hosted_status::ok && readable(server.wake()));
        CHECK(server.consume_wake() == hosted_status::ok);
        CHECK(!readable(server.wake()));
        CHECK(server.receive({}).status == shared_status::insufficient_capacity);
        for (std::uint8_t value = 0; value < 8; ++value)
        {
            std::uint8_t output = 0;
            const auto result = server.receive({&output, 1});
            CHECK(result.status == shared_status::ok && result.contract_id == value &&
                  output == value);
        }
        CHECK(server.receive({}).status == shared_status::empty);
        CHECK(server.notify_peer() == hosted_status::ok);
        CHECK(client.consume_wake() == hosted_status::ok);
    }
    CHECK(client.send(99, {}).publication == shared_status::ok);
    CHECK(client.shutdown_send().publication == shared_status::ok);
    CHECK(server.consume_wake() == hosted_status::ok);
    CHECK(server.receive({}).status == shared_status::ok);
    CHECK(server.receive({}).status == shared_status::closed);
    finish_close(client);
    const auto deadline = now() + k_timeout;
    while (server.state() != hosted_state::peer_closed)
    {
        CHECK(now() < deadline);
        const auto status = server.progress(now());
        CHECK(status == hosted_status::ok || status == hosted_status::peer_closed);
        wait_native(server);
    }
    finish_close(server);
}
bool deny(void* context, hosted_peer) noexcept
{
    ++*static_cast<unsigned*>(context);
    return false;
}
void failures(const char* name)
{
#if defined(_WIN32)
    capture_handles();
#endif
    const auto baseline = resources();
    hosted_connection server;
    hosted_connection client;
    CHECK(server.listen("invalid/name", {8, 1}, {}, now() + k_timeout) ==
          hosted_status::invalid_argument);
    CHECK(client.connect(name, 3, {}, now() + k_timeout) == hosted_status::invalid_argument);
    const auto deadline = now() + k_timeout;
    CHECK(server.listen(name, {8, 1}, {}, deadline) == hosted_status::pending);
    CHECK(server.progress(deadline) == hosted_status::timed_out);
    finish_close(server);
    std::fprintf(stderr, "after listen timeout resources=%zu\n", resources());
    unsigned denied = 0;
    CHECK(server.listen(name, {8, 1}, {&denied, deny}, now() + k_timeout) ==
          hosted_status::pending);
    CHECK(client.connect(name, 8, {}, now() + k_timeout) == hosted_status::pending);
    while (denied == 0)
    {
        const auto connected = client.progress(now());
        CHECK(connected == hosted_status::pending || connected == hosted_status::ok);
        const auto accepted = server.progress(now());
        CHECK(accepted == hosted_status::pending || accepted == hosted_status::permission_denied);
    }
    CHECK(denied == 1);
    finish_close(client);
    finish_close(server);
    std::fprintf(stderr, "after authorization denial resources=%zu\n", resources());
    // Expire while a client handshake read is pending. Windows must reap
    // CancelIoEx without freeing its persistent OVERLAPPED or blocking here.
    const auto read_deadline = now() + k_timeout;
    CHECK(server.listen(name, {8, 3}, {}, read_deadline) == hosted_status::pending);
    CHECK(client.connect(name, 8, {}, read_deadline) == hosted_status::pending);
    while (client.state() != hosted_state::offer_receive)
    {
        CHECK(now() < read_deadline);
        CHECK(client.progress(now()) == hosted_status::pending);
    }
    CHECK(client.progress(now()) == hosted_status::pending);
    CHECK(client.progress(read_deadline) == hosted_status::timed_out);
    finish_close(client);
    finish_close(server);
    std::fprintf(stderr, "after read timeout resources=%zu\n", resources());
    // Reject a capacity offer before attaching a mapping.
    const auto offer_deadline = now() + k_timeout;
    CHECK(server.listen(name, {8, 4}, {}, offer_deadline) == hosted_status::pending);
    CHECK(client.connect(name, 1, {}, offer_deadline) == hosted_status::pending);
    bool rejected = false;
    while (!rejected)
    {
        CHECK(now() < offer_deadline);
        const auto server_status = server.progress(now());
        CHECK(server_status == hosted_status::pending || server_status == hosted_status::ok);
        const auto client_status = client.progress(now());
        rejected = client_status == hosted_status::protocol_error;
        CHECK(rejected || client_status == hosted_status::pending);
    }
    finish_close(client);
    finish_close(server);
    resources_restored(baseline);
}
int child_mode(const char* name, const char* mode)
{
    hosted_connection connection;
    if (std::strcmp(mode, "servercrash") == 0)
    {
        CHECK(connection.listen(name, {8, 51}, {}, now() + k_timeout) == hosted_status::pending);
        for (;;)
        {
#if defined(_WIN32)
            ::Sleep(INFINITE);
#else
            ::pause();
#endif
        }
    }
    CHECK(connection.connect(name, 8, {}, now() + k_timeout) == hosted_status::pending);
    ready(connection);
    if (std::strcmp(mode, "crash") == 0)
    {
        const std::uint8_t value = 91;
        CHECK(connection.send(77, {&value, 1}).publication == shared_status::ok);
        for (;;)
        {
#if defined(_WIN32)
            ::Sleep(INFINITE);
#else
            ::pause();
#endif
        }
    }
    pending_request storage[8];
    rpc_tracker tracker(connection.sender(hosted_wake::caller_managed), storage);
    for (std::uint32_t batch = 0; batch < k_requests; batch += k_batch)
    {
        request_key keys[8]{};
        for (std::uint32_t i = 0; i < k_batch; ++i)
        {
            const auto value = static_cast<std::uint8_t>(batch + i);
            const auto result = tracker.submit(batch + i, {&value, 1});
            CHECK(result.status == rpc_status::ok);
            keys[i] = result.key;
        }
        CHECK(connection.notify_peer() == hosted_status::ok);
        std::uint32_t received = 0;
        const auto deadline = now() + k_timeout;
        while (received < k_batch)
        {
            CHECK(now() < deadline);
            const auto wake = connection.consume_wake();
            CHECK(wake == hosted_status::ok || wake == hosted_status::pending);
            while (received < k_batch)
            {
                std::uint8_t bytes[64]{};
                const auto message = connection.receive(bytes);
                if (message.status == shared_status::empty)
                {
                    break;
                }
                CHECK(message.status == shared_status::ok);
                CHECK(tracker.accept_response(message.contract_id, {bytes, message.size}) ==
                      rpc_status::ok);
                ++received;
            }
            if (received < k_batch)
            {
                wait_native(connection);
            }
        }
        for (std::uint32_t i = 0; i < k_batch; ++i)
        {
            std::uint8_t value = 0;
            const auto result = tracker.take(keys[i], {&value, 1});
            CHECK(result.status == rpc_status::ok && result.state == rpc_state::responded &&
                  value == static_cast<std::uint8_t>(batch + i));
        }
    }
    CHECK(connection.shutdown_send().publication == shared_status::ok);
    const auto deadline = now() + k_timeout;
    while (connection.receive({}).status != shared_status::closed)
    {
        CHECK(now() < deadline);
        wait_native(connection);
    }
    finish_close(connection);
    return 0;
}
#if defined(_WIN32)
using child_handle = HANDLE;
child_handle spawn(const char* name, const char* mode)
{
    wchar_t executable[512]{};
    CHECK(::GetModuleFileNameW(nullptr, executable, 512) != 0);
    wchar_t command[1024]{};
    CHECK(std::swprintf(command, 1024, L"\"%ls\" --client %hs %hs", executable, name, mode) > 0);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    CHECK(::CreateProcessW(executable, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                           &startup, &process));
    ::CloseHandle(process.hThread);
    return process.hProcess;
}
void terminate(child_handle child)
{
    CHECK(::TerminateProcess(child, 9));
}
void join(child_handle child, bool killed)
{
    CHECK(::WaitForSingleObject(child, 5000) == WAIT_OBJECT_0);
    DWORD status = 0;
    CHECK(::GetExitCodeProcess(child, &status));
    CHECK(status == (killed ? 9U : 0U));
    CHECK(::CloseHandle(child));
}
#else
using child_handle = pid_t;
child_handle spawn(const char* name, const char* mode)
{
    const auto child = ::fork();
    CHECK(child >= 0);
    if (child == 0)
    {
#if defined(__APPLE__)
        char executable[1024]{};
        std::uint32_t size = sizeof(executable);
        CHECK(::_NSGetExecutablePath(executable, &size) == 0);
#else
        const char* executable = "/proc/self/exe";
#endif
        ::execl(executable, "aether_hosted_ipc_tests", "--client", name, mode, nullptr);
        ::_exit(127);
    }
    return child;
}
void terminate(child_handle child)
{
    CHECK(::kill(child, SIGKILL) == 0);
}
void join(child_handle child, bool killed)
{
    int status = 0;
    CHECK(::waitpid(child, &status, 0) == child);
    CHECK(killed ? WIFSIGNALED(status) : (WIFEXITED(status) && WEXITSTATUS(status) == 0));
}
#endif
void server_crash_recovery(const char* name)
{
    auto child = spawn(name, "servercrash");
    hosted_connection client;
    const auto deadline = now() + k_timeout;
    for (;;)
    {
        CHECK(now() < deadline);
        if (client.state() == hosted_state::closed)
        {
            CHECK(client.connect(name, 8, {}, deadline) == hosted_status::pending);
        }
        const auto status = client.progress(now());
        if (client.state() == hosted_state::offer_receive)
        {
            break;
        }
        if (status != hosted_status::pending && status != hosted_status::ok)
        {
            finish_close(client);
        }
        wait_native(client);
    }
    terminate(child);
    join(child, true);
    finish_close(client);
    hosted_connection replacement;
    CHECK(replacement.listen(name, {8, 52}, {}, now() + k_timeout) == hosted_status::pending);
    finish_close(replacement);
}
void processes(const char* name)
{
#if defined(_WIN32)
    capture_handles();
#endif
    const auto baseline = resources();
    hosted_connection server;
    CHECK(server.listen(name, {8, 101}, {}, now() + k_timeout) == hosted_status::pending);
    auto child = spawn(name, "crash");
    ready(server);
    const auto old_sender = server.sender();
    const auto deadline = now() + k_timeout;
    while (!readable(server.wake()))
    {
        CHECK(now() < deadline);
        wait_native(server);
    }
    terminate(child);
    join(child, true);
    const auto wake = server.consume_wake();
    CHECK(wake == hosted_status::ok || wake == hosted_status::peer_closed);
    while (server.state() != hosted_state::peer_closed)
    {
        CHECK(now() < deadline);
        const auto status = server.progress(now());
        CHECK(status == hosted_status::ok || status == hosted_status::peer_closed);
        wait_native(server);
    }
    std::uint8_t value = 0;
    CHECK(server.receive({&value, 1}).status == shared_status::ok && value == 91);
    CHECK(server.receive({}).status == shared_status::empty);
    finish_close(server);
    for (std::uint64_t round = 0; round < 2; ++round)
    {
        CHECK(server.listen(name, {8, 102 + round}, {}, now() + k_timeout) ==
              hosted_status::pending);
        child = spawn(name, "rpc");
        ready(server);
        CHECK(old_sender.send(101, 0, {}) == error::stale_generation);
        std::uint32_t received = 0;
        const auto limit = now() + k_timeout;
        while (received < k_requests)
        {
            CHECK(now() < limit);
            const auto cleared = server.consume_wake();
            CHECK(cleared == hosted_status::ok || cleared == hosted_status::pending);
            while (received < k_requests)
            {
                std::uint8_t bytes[64]{};
                const auto message = server.receive(bytes);
                if (message.status == shared_status::empty)
                {
                    break;
                }
                CHECK(message.status == shared_status::ok && message.contract_id == received);
                const auto request = decode_request({bytes, message.size});
                CHECK(request.status == rpc_status::ok && request.key.generation == 102 + round);
                CHECK(send_response(server.sender(hosted_wake::caller_managed), server.generation(),
                                    message.contract_id, request.key, 42,
                                    request.payload) == error::ok);
                ++received;
                if (received % k_batch == 0)
                {
                    CHECK(server.notify_peer() == hosted_status::ok);
                }
            }
            if (received < k_requests)
            {
                wait_native(server);
            }
        }
        CHECK(server.shutdown_send().publication == shared_status::ok);
        while (server.receive({}).status != shared_status::closed)
        {
            CHECK(now() < limit);
            wait_native(server);
        }
        join(child, false);
        finish_close(server);
    }
    resources_restored(baseline);
}
} // namespace
int main(int argc, char** argv)
{
    if (argc == 4 && std::strcmp(argv[1], "--client") == 0)
    {
        return child_mode(argv[2], argv[3]);
    }
    char name[49]{};
    std::snprintf(name, sizeof(name), "aether-hosted-%u", pid());
    lifecycle(name); // Also warms up native libraries before resource-count checks.
    failures(name);
    server_crash_recovery(name);
    processes(name);
#if defined(_WIN32)
    std::puts("AETHER HOSTED IPC PASS: Windows API backend; record native OS or compatibility "
              "runtime separately");
#elif defined(__APPLE__)
    std::puts("AETHER HOSTED IPC PASS: macOS native backend");
#else
    std::puts("AETHER HOSTED IPC PASS: real Linux POSIX backend only, not macOS native evidence");
#endif
    return 0;
}

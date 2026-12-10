// SPDX-License-Identifier: MIT
// Retains native overlapped named-pipe/mapping concepts from Aether's MIT-licensed
// src/PlatformWindows.cpp. All operation state is caller-owned; no blocking waits,
// global maps, receiver threads or Vortex/RunLoop dependencies are retained.
#include "aether/transports/hosted_ipc.hpp"
#include "internal.hpp"

#include <aclapi.h>
#include <bcrypt.h>
#include <cstring>

namespace aether::transports
{
namespace
{
void release(HANDLE& handle) noexcept
{
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE)
    {
        ::CloseHandle(handle);
    }
    handle = nullptr;
}
bool user_of(HANDLE process, std::byte* storage, DWORD size) noexcept
{
    HANDLE token = nullptr;
    if (!::OpenProcessToken(process, TOKEN_QUERY, &token))
    {
        return false;
    }
    DWORD needed = 0;
    const bool result = ::GetTokenInformation(token, TokenUser, storage, size, &needed) != FALSE;
    const DWORD error = ::GetLastError();
    ::CloseHandle(token);
    if (!result)
    {
        ::SetLastError(error);
    }
    return result;
}
struct user_security
{
    alignas(TOKEN_USER) std::byte token[256]{};
    alignas(ACL) std::byte acl[256]{};
    SECURITY_DESCRIPTOR descriptor{};
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), &descriptor, FALSE};
    bool prepare() noexcept
    {
        if (!user_of(::GetCurrentProcess(), token, sizeof(token)))
        {
            return false;
        }
        auto* access = reinterpret_cast<ACL*>(acl);
        const auto sid = reinterpret_cast<TOKEN_USER*>(token)->User.Sid;
        return ::InitializeAcl(access, sizeof(acl), ACL_REVISION) &&
               ::AddAccessAllowedAce(access, ACL_REVISION, GENERIC_ALL, sid) &&
               ::InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) &&
               ::SetSecurityDescriptorDacl(&descriptor, TRUE, access, FALSE);
    }
};
void pipe_name(const char* name, wchar_t* output) noexcept
{
    constexpr wchar_t prefix[] = L"\\\\.\\pipe\\aether_native_";
    std::size_t position = 0;
    for (wchar_t value : prefix)
    {
        if (value != 0)
        {
            output[position++] = value;
        }
    }
    for (std::size_t i = 0; name[i] != 0; ++i)
    {
        output[position++] = static_cast<unsigned char>(name[i]);
    }
    output[position] = 0;
}
void object_name(const std::uint8_t* nonce, wchar_t suffix, wchar_t* output) noexcept
{
    constexpr wchar_t prefix[] = L"Local\\aether_native_";
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::size_t position = 0;
    for (wchar_t value : prefix)
    {
        if (value != 0)
        {
            output[position++] = value;
        }
    }
    for (std::size_t i = 0; i < 16; ++i)
    {
        output[position++] = hex[nonce[i] >> 4];
        output[position++] = hex[nonce[i] & 15];
    }
    output[position++] = L'_';
    output[position++] = suffix;
    output[position] = 0;
}
std::size_t mapping_size(std::uint32_t capacity) noexcept
{
    const auto size = shared_region_size(capacity);
    return ((size.bytes + k_shared_alignment - 1) & ~(k_shared_alignment - 1)) * 2;
}
} // namespace
void hosted_connection::transition(hosted_state next) noexcept
{
    m_state = next;
    m_offset = 0;
    if (m_io.hEvent != nullptr)
    {
        ::SetEvent(m_io.hEvent);
    }
}
hosted_status hosted_connection::close() noexcept
{
    if (m_io_active)
    {
        if (m_state != hosted_state::closing)
        {
            // Cancellation is asynchronous. Never free OVERLAPPED/buffer until reaped.
            if (!::CancelIoEx(m_pipe, &m_io) && ::GetLastError() != ERROR_NOT_FOUND)
            {
                m_error = ::GetLastError();
            }
            m_state = hosted_state::closing;
        }
        DWORD done = 0;
        if (!::GetOverlappedResult(m_pipe, &m_io, &done, FALSE) &&
            ::GetLastError() == ERROR_IO_INCOMPLETE)
        {
            return hosted_status::pending;
        }
        m_io_active = false;
    }
    if (m_mapping != nullptr)
    {
        ::UnmapViewOfFile(m_mapping);
        m_mapping = nullptr;
    }
    release(m_memory);
    release(m_wake);
    release(m_peer_wake);
    release(m_peer_process);
    release(m_pipe);
    m_pipe = INVALID_HANDLE_VALUE;
    release(m_io.hEvent);
    m_io = {};
    m_mapping_size = 0;
    m_generation = 0;
    m_state = hosted_state::closed;
    return hosted_status::ok;
}
hosted_status hosted_connection::listen(std::string_view name, hosted_options options,
                                        hosted_policy policy, std::uint64_t deadline_ns) noexcept
{
    if (m_state != hosted_state::closed)
    {
        return hosted_status::invalid_state;
    }
    if (!detail::valid_name(name) || !detail::valid_capacity(options.capacity) ||
        options.generation == 0 || deadline_ns == 0)
    {
        return hosted_status::invalid_argument;
    }
    std::memcpy(m_name, name.data(), name.size());
    m_name[name.size()] = 0;
    wchar_t endpoint[96]{};
    pipe_name(m_name, endpoint);
    user_security security;
    if (!security.prepare())
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    m_pipe = ::CreateNamedPipeW(
        endpoint, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 64, 64, 0,
        &security.attributes);
    if (m_pipe == INVALID_HANDLE_VALUE)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    m_io.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (m_io.hEvent == nullptr)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    m_server = true;
    m_capacity = options.capacity;
    m_generation = options.generation;
    m_deadline = deadline_ns;
    m_policy = policy;
    m_error = 0;
    m_state = hosted_state::listening;
    if (::ConnectNamedPipe(m_pipe, &m_io))
    {
        ::SetEvent(m_io.hEvent);
    }
    else
    {
        const DWORD error = ::GetLastError();
        if (error == ERROR_IO_PENDING)
        {
            m_io_active = true;
        }
        else if (error == ERROR_PIPE_CONNECTED)
        {
            ::SetEvent(m_io.hEvent);
        }
        else
        {
            return fail(hosted_status::system_error, error);
        }
    }
    return hosted_status::pending;
}
hosted_status hosted_connection::connect(std::string_view name, std::uint32_t maximum_capacity,
                                         hosted_policy policy, std::uint64_t deadline_ns) noexcept
{
    if (m_state != hosted_state::closed)
    {
        return hosted_status::invalid_state;
    }
    if (!detail::valid_name(name) || !detail::valid_capacity(maximum_capacity) || deadline_ns == 0)
    {
        return hosted_status::invalid_argument;
    }
    std::memcpy(m_name, name.data(), name.size());
    m_name[name.size()] = 0;
    m_io.hEvent = ::CreateEventW(nullptr, TRUE, TRUE, nullptr);
    if (m_io.hEvent == nullptr)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    m_server = false;
    m_maximum = maximum_capacity;
    m_deadline = deadline_ns;
    m_policy = policy;
    m_error = 0;
    transition(hosted_state::connecting);
    return hosted_status::pending;
}
hosted_status hosted_connection::authorize_peer() noexcept
{
    ULONG pid = 0;
    const BOOL identified = m_server ? ::GetNamedPipeClientProcessId(m_pipe, &pid)
                                     : ::GetNamedPipeServerProcessId(m_pipe, &pid);
    if (!identified || pid == 0)
    {
        return fail(hosted_status::permission_denied, ::GetLastError());
    }
    m_peer_process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (m_peer_process == nullptr)
    {
        return fail(hosted_status::permission_denied, ::GetLastError());
    }
    alignas(TOKEN_USER) std::byte local[256]{};
    alignas(TOKEN_USER) std::byte remote[256]{};
    if (!user_of(::GetCurrentProcess(), local, sizeof(local)) ||
        !user_of(m_peer_process, remote, sizeof(remote)) ||
        !::EqualSid(reinterpret_cast<TOKEN_USER*>(local)->User.Sid,
                    reinterpret_cast<TOKEN_USER*>(remote)->User.Sid))
    {
        return fail(hosted_status::permission_denied, ::GetLastError());
    }
    m_peer = {pid, 0, 0};
    if (m_policy.authorize != nullptr && !m_policy.authorize(m_policy.context, m_peer))
    {
        return fail(hosted_status::permission_denied);
    }
    return hosted_status::ok;
}
hosted_status hosted_connection::create_region() noexcept
{
    if (::BCryptGenRandom(nullptr, m_nonce, sizeof(m_nonce), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
    {
        return fail(hosted_status::system_error, ERROR_GEN_FAILURE);
    }
    user_security security;
    if (!security.prepare())
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    wchar_t name[64]{};
    m_mapping_size = mapping_size(m_capacity);
    object_name(m_nonce, L'm', name);
    ::SetLastError(ERROR_SUCCESS);
    m_memory = ::CreateFileMappingW(INVALID_HANDLE_VALUE, &security.attributes, PAGE_READWRITE, 0,
                                    static_cast<DWORD>(m_mapping_size), name);
    if (m_memory == nullptr || ::GetLastError() == ERROR_ALREADY_EXISTS)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    object_name(m_nonce, L's', name);
    ::SetLastError(ERROR_SUCCESS);
    m_wake = ::CreateEventW(&security.attributes, TRUE, FALSE, name);
    if (m_wake == nullptr || ::GetLastError() == ERROR_ALREADY_EXISTS)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    object_name(m_nonce, L'c', name);
    ::SetLastError(ERROR_SUCCESS);
    m_peer_wake = ::CreateEventW(&security.attributes, TRUE, FALSE, name);
    if (m_peer_wake == nullptr || ::GetLastError() == ERROR_ALREADY_EXISTS)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    m_mapping = static_cast<std::byte*>(
        ::MapViewOfFile(m_memory, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, m_mapping_size));
    if (m_mapping == nullptr)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    return attach_region(true);
}
hosted_status hosted_connection::open_region() noexcept
{
    if (!parse_offer())
    {
        return fail(hosted_status::protocol_error);
    }
    wchar_t name[64]{};
    object_name(m_nonce, L'm', name);
    m_memory = ::OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name);
    if (m_memory == nullptr)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    object_name(m_nonce, L'c', name);
    m_wake = ::OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, name);
    object_name(m_nonce, L's', name);
    m_peer_wake = ::OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, name);
    if (m_wake == nullptr || m_peer_wake == nullptr)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    m_mapping_size = mapping_size(m_capacity);
    m_mapping = static_cast<std::byte*>(
        ::MapViewOfFile(m_memory, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, m_mapping_size));
    if (m_mapping == nullptr)
    {
        return fail(hosted_status::system_error, ::GetLastError());
    }
    return attach_region(false);
}
hosted_status hosted_connection::transfer(bool writing, std::uint32_t size) noexcept
{
    DWORD done = 0;
    if (m_io_active)
    {
        if (!::GetOverlappedResult(m_pipe, &m_io, &done, FALSE))
        {
            const DWORD error = ::GetLastError();
            if (error == ERROR_IO_INCOMPLETE)
            {
                return hosted_status::pending;
            }
            m_io_active = false;
            return fail(error == ERROR_BROKEN_PIPE || error == ERROR_NO_DATA
                            ? hosted_status::peer_closed
                            : hosted_status::system_error,
                        error);
        }
        m_io_active = false;
    }
    else
    {
        ::ResetEvent(m_io.hEvent);
        m_io.Internal = 0;
        m_io.InternalHigh = 0;
        m_io.Offset = 0;
        m_io.OffsetHigh = 0;
        const BOOL completed =
            writing ? ::WriteFile(m_pipe, m_transfer + m_offset, size - m_offset, &done, &m_io)
                    : ::ReadFile(m_pipe, m_transfer + m_offset, size - m_offset, &done, &m_io);
        if (!completed)
        {
            const DWORD error = ::GetLastError();
            if (error == ERROR_IO_PENDING)
            {
                m_io_active = true;
                return hosted_status::pending;
            }
            return fail(error == ERROR_BROKEN_PIPE || error == ERROR_NO_DATA
                            ? hosted_status::peer_closed
                            : hosted_status::system_error,
                        error);
        }
    }
    if (done == 0 || done > size - m_offset)
    {
        return fail(hosted_status::protocol_error);
    }
    m_offset += done;
    if (m_offset == size)
    {
        return hosted_status::ok;
    }
    ::SetEvent(m_io.hEvent); // A partial immediate completion needs another caller step.
    return hosted_status::pending;
}
hosted_status hosted_connection::arm_liveness() noexcept
{
    ::ResetEvent(m_io.hEvent);
    m_io.Internal = 0;
    m_io.InternalHigh = 0;
    m_io.Offset = 0;
    m_io.OffsetHigh = 0;
    DWORD done = 0;
    if (::ReadFile(m_pipe, m_transfer, 1, &done, &m_io))
    {
        return fail(hosted_status::protocol_error);
    } // No control payload is valid after ACK.
    const DWORD error = ::GetLastError();
    if (error == ERROR_IO_PENDING)
    {
        m_io_active = true;
        return hosted_status::ok;
    }
    if (error == ERROR_BROKEN_PIPE || error == ERROR_NO_DATA)
    {
        transition(hosted_state::peer_closed);
        return hosted_status::peer_closed;
    }
    return fail(hosted_status::system_error, error);
}
hosted_status hosted_connection::progress(std::uint64_t now_ns) noexcept
{
    if (m_state == hosted_state::closing)
    {
        return close();
    }
    if (m_state == hosted_state::closed)
    {
        return hosted_status::invalid_state;
    }
    if (m_state == hosted_state::peer_closed)
    {
        return hosted_status::peer_closed;
    }
    if (m_state != hosted_state::ready && now_ns >= m_deadline)
    {
        return fail(hosted_status::timed_out);
    }
    if (m_state == hosted_state::listening)
    {
        if (m_io_active)
        {
            DWORD done = 0;
            if (!::GetOverlappedResult(m_pipe, &m_io, &done, FALSE))
            {
                const DWORD error = ::GetLastError();
                if (error == ERROR_IO_INCOMPLETE)
                {
                    return hosted_status::pending;
                }
                m_io_active = false;
                return fail(hosted_status::system_error, error);
            }
            m_io_active = false;
        }
        const auto authorized = authorize_peer();
        if (authorized != hosted_status::ok)
        {
            return authorized;
        }
        const auto created = create_region();
        if (created != hosted_status::ok)
        {
            return created;
        }
        prepare_offer();
        transition(hosted_state::offer_send);
        return hosted_status::pending;
    }
    if (m_state == hosted_state::connecting)
    {
        wchar_t endpoint[96]{};
        pipe_name(m_name, endpoint);
        m_pipe = ::CreateFileW(
            endpoint, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (m_pipe == INVALID_HANDLE_VALUE)
        {
            const DWORD error = ::GetLastError();
            if (error == ERROR_PIPE_BUSY || error == ERROR_FILE_NOT_FOUND)
            {
                ::ResetEvent(m_io.hEvent);
                return hosted_status::pending;
            } // Caller retry timer; no WaitNamedPipe.
            return fail(hosted_status::system_error, error);
        }
        const auto authorized = authorize_peer();
        if (authorized != hosted_status::ok)
        {
            return authorized;
        }
        transition(hosted_state::offer_receive);
        return hosted_status::pending;
    }
    if (m_state == hosted_state::offer_send)
    {
        const auto result = transfer(true, sizeof(m_transfer));
        if (result != hosted_status::ok)
        {
            return result;
        }
        transition(hosted_state::ack_receive);
        return hosted_status::pending;
    }
    if (m_state == hosted_state::offer_receive)
    {
        const auto result = transfer(false, sizeof(m_transfer));
        if (result != hosted_status::ok)
        {
            return result;
        }
        const auto opened = open_region();
        if (opened != hosted_status::ok)
        {
            return opened;
        }
        m_transfer[0] = 0xa5;
        transition(hosted_state::ack_send);
        return hosted_status::pending;
    }
    if (m_state == hosted_state::ack_send || m_state == hosted_state::ack_receive)
    {
        const auto result = transfer(m_state == hosted_state::ack_send, 1);
        if (result != hosted_status::ok)
        {
            return result;
        }
        if (m_transfer[0] != 0xa5)
        {
            return fail(hosted_status::protocol_error);
        }
        transition(hosted_state::ready);
        return arm_liveness();
    }
    DWORD done = 0;
    if (!::GetOverlappedResult(m_pipe, &m_io, &done, FALSE))
    {
        const DWORD error = ::GetLastError();
        if (error == ERROR_IO_INCOMPLETE)
        {
            return hosted_status::ok;
        }
        m_io_active = false;
        if (error == ERROR_BROKEN_PIPE || error == ERROR_NO_DATA)
        {
            transition(hosted_state::peer_closed);
            return hosted_status::peer_closed;
        }
        return fail(hosted_status::system_error, error);
    }
    m_io_active = false;
    return fail(hosted_status::protocol_error);
}
hosted_readiness hosted_connection::control() const noexcept
{
    if (m_state == hosted_state::closed || m_state == hosted_state::peer_closed ||
        (m_state == hosted_state::connecting && m_pipe == INVALID_HANDLE_VALUE))
    {
        return {};
    }
    return {reinterpret_cast<std::intptr_t>(m_io.hEvent), hosted_interest::signaled};
}
hosted_readiness hosted_connection::wake() const noexcept
{
    return m_state == hosted_state::ready || m_state == hosted_state::peer_closed
               ? hosted_readiness{reinterpret_cast<std::intptr_t>(m_wake),
                                  hosted_interest::signaled}
               : hosted_readiness{};
}
hosted_status hosted_connection::notify_peer() noexcept
{
    if (m_state != hosted_state::ready)
    {
        return hosted_status::invalid_state;
    }
    if (::SetEvent(m_peer_wake))
    {
        return hosted_status::ok;
    }
    m_error = ::GetLastError();
    return hosted_status::system_error;
}
hosted_status hosted_connection::consume_wake() noexcept
{
    if (m_state != hosted_state::ready && m_state != hosted_state::peer_closed)
    {
        return hosted_status::invalid_state;
    }
    // Reset before draining shared state: concurrent SetEvent is either consumed
    // with its already-published data, or remains set after this reset.
    if (::ResetEvent(m_wake))
    {
        return hosted_status::ok;
    }
    m_error = ::GetLastError();
    return hosted_status::system_error;
}
} // namespace aether::transports

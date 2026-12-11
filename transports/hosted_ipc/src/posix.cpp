// SPDX-License-Identifier: MIT
// Native primitives preserve the useful design of Aether's src/PlatformMac.cpp
// (same project, MIT): Unix sockets, SCM_RIGHTS and immediately unlinked POSIX shm.
// New caller-driven lifecycle; no legacy blocking waits, globals or receiver threads.
#include "aether/transports/hosted_ipc.hpp"
#include "internal.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/mman.h>
#if defined(__APPLE__)
#include <sys/random.h>
#endif
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace aether::transports
{
namespace
{
constexpr std::uint8_t k_ack = 0xa5;
constexpr std::uint8_t k_wake = 0x5a;
#if defined(__APPLE__)
constexpr int k_send_flags = 0;
#else
constexpr int k_send_flags = MSG_NOSIGNAL;
#endif
bool retryable(int error) noexcept
{
    return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
}
void release(int& descriptor) noexcept
{
    if (descriptor >= 0)
    {
        ::close(descriptor);
        descriptor = -1;
    }
}
bool configure(int descriptor) noexcept
{
    const int flags = ::fcntl(descriptor, F_GETFL);
    if (flags < 0 || ::fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) != 0 ||
        ::fcntl(descriptor, F_SETFD, FD_CLOEXEC) != 0)
    {
        return false;
    }
#if defined(__APPLE__)
    const int enabled = 1;
    if (::setsockopt(descriptor, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0)
    {
        return false;
    }
#endif
    return true;
}
bool address_for(std::string_view name, sockaddr_un& address) noexcept
{
    char directory[48]{};
    std::snprintf(directory, sizeof(directory), "/tmp/aether-native-%u",
                  static_cast<unsigned>(::geteuid()));
    if (::mkdir(directory, 0700) != 0 && errno != EEXIST)
    {
        return false;
    }
    struct stat metadata{};
    if (::lstat(directory, &metadata) != 0 || !S_ISDIR(metadata.st_mode) ||
        metadata.st_uid != ::geteuid() || (metadata.st_mode & 077) != 0)
    {
        errno = EACCES;
        return false;
    }
    address = {};
    address.sun_family = AF_UNIX;
    const int written = std::snprintf(address.sun_path, sizeof(address.sun_path), "%s/%.*s.sock",
                                      directory, static_cast<int>(name.size()), name.data());
    if (written < 0 || static_cast<std::size_t>(written) >= sizeof(address.sun_path))
    {
        errno = ENAMETOOLONG;
        return false;
    }
#if defined(__APPLE__)
    address.sun_len = static_cast<std::uint8_t>(sizeof(address));
#endif
    return true;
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
}
hosted_status hosted_connection::close() noexcept
{
    release(m_listener);
    release(m_socket);
    release(m_memory);
    if (m_mapping != nullptr)
    {
        ::munmap(m_mapping, m_mapping_size);
        m_mapping = nullptr;
    }
    if (m_path_inode != 0)
    {
        struct stat metadata{};
        if (::lstat(m_path, &metadata) == 0 &&
            static_cast<std::uint64_t>(metadata.st_dev) == m_path_device &&
            static_cast<std::uint64_t>(metadata.st_ino) == m_path_inode &&
            S_ISSOCK(metadata.st_mode))
        {
            ::unlink(m_path);
        }
    }
    release(m_lock);
    m_path_inode = 0;
    m_path_device = 0;
    m_mapping_size = 0;
    m_generation = 0;
    m_rights_sent = false;
    m_connect_pending = false;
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
    sockaddr_un address{};
    if (!address_for(name, address))
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    // Serialize endpoint ownership, including stale socket recovery after server
    // process death. The private lock file persists; unlinking it would split locks.
    char lock_path[128]{};
    std::snprintf(lock_path, sizeof(lock_path), "%s.lock", address.sun_path);
    m_lock = ::open(lock_path, O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
    struct stat lock_metadata{};
    if (m_lock < 0 || ::fstat(m_lock, &lock_metadata) != 0 || !S_ISREG(lock_metadata.st_mode) ||
        lock_metadata.st_uid != ::geteuid() || (lock_metadata.st_mode & 077) != 0 ||
        ::fcntl(m_lock, F_SETFD, FD_CLOEXEC) != 0 || ::flock(m_lock, LOCK_EX | LOCK_NB) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    struct stat old_socket{};
    if (::lstat(address.sun_path, &old_socket) == 0)
    {
        if (!S_ISSOCK(old_socket.st_mode) || old_socket.st_uid != ::geteuid())
        {
            return fail(hosted_status::permission_denied);
        }
        const int probe = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (probe < 0)
        {
            return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
        }
        if (!configure(probe))
        {
            const int error = errno;
            ::close(probe);
            return fail(hosted_status::system_error, static_cast<std::uint32_t>(error));
        }
        const int connected =
            ::connect(probe, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
        const int error = errno;
        ::close(probe);
        if (connected == 0 || (error != ECONNREFUSED && error != ENOENT))
        {
            return fail(hosted_status::system_error, EADDRINUSE);
        }
        struct stat current{};
        if (::lstat(address.sun_path, &current) == 0 && current.st_dev == old_socket.st_dev &&
            current.st_ino == old_socket.st_ino)
        {
            if (::unlink(address.sun_path) != 0)
            {
                return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
            }
        }
        else
        {
            return fail(hosted_status::system_error, EADDRINUSE);
        }
    }
    else if (errno != ENOENT)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    m_listener = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (m_listener < 0 || !configure(m_listener) ||
        ::bind(m_listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    struct stat metadata{};
    if (::lstat(address.sun_path, &metadata) != 0)
    {
        const int error = errno;
        ::unlink(address.sun_path);
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(error));
    }
    std::memcpy(m_path, address.sun_path, sizeof(m_path));
    m_path_device = static_cast<std::uint64_t>(metadata.st_dev);
    m_path_inode = static_cast<std::uint64_t>(metadata.st_ino);
    if (::listen(m_listener, 1) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    m_server = true;
    m_capacity = options.capacity;
    m_generation = options.generation;
    m_deadline = deadline_ns;
    m_policy = policy;
    m_error = 0;
    transition(hosted_state::listening);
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
    sockaddr_un address{};
    if (!address_for(name, address))
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    std::memcpy(m_path, address.sun_path, sizeof(m_path));
    m_socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (m_socket < 0 || !configure(m_socket))
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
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
#if defined(__APPLE__)
    uid_t uid{};
    gid_t gid{};
    if (::getpeereid(m_socket, &uid, &gid) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    pid_t pid = 0;
#ifdef LOCAL_PEERPID
    socklen_t bytes = sizeof(pid);
    if (::getsockopt(m_socket, SOL_LOCAL, LOCAL_PEERPID, &pid, &bytes) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
#endif
#else
    ucred credentials{};
    socklen_t bytes = sizeof(credentials);
    if (::getsockopt(m_socket, SOL_SOCKET, SO_PEERCRED, &credentials, &bytes) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    const auto uid = credentials.uid;
    const auto gid = credentials.gid;
    const auto pid = credentials.pid;
#endif
    if (uid != ::geteuid())
    {
        return fail(hosted_status::permission_denied);
    }
    m_peer = {static_cast<std::uint64_t>(pid), uid, gid};
    if (m_policy.authorize != nullptr && !m_policy.authorize(m_policy.context, m_peer))
    {
        return fail(hosted_status::permission_denied);
    }
    return hosted_status::ok;
}
hosted_status hosted_connection::create_region() noexcept
{
    if (::getentropy(m_nonce, sizeof(m_nonce)) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    constexpr char hex[] = "0123456789abcdef";
    char name[29] = "/ah_";
    for (std::size_t i = 0; i < 12; ++i)
    {
        name[4 + 2 * i] = hex[m_nonce[i] >> 4];
        name[5 + 2 * i] = hex[m_nonce[i] & 15];
    }
    m_memory = ::shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (m_memory < 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    if (::shm_unlink(name) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    m_mapping_size = mapping_size(m_capacity);
    if (::fcntl(m_memory, F_SETFD, FD_CLOEXEC) != 0 ||
        ::ftruncate(m_memory, static_cast<off_t>(m_mapping_size)) != 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    void* mapping =
        ::mmap(nullptr, m_mapping_size, PROT_READ | PROT_WRITE, MAP_SHARED, m_memory, 0);
    if (mapping == MAP_FAILED)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    m_mapping = static_cast<std::byte*>(mapping);
    return attach_region(true);
}
hosted_status hosted_connection::send_offer() noexcept
{
    iovec vector{m_transfer + m_offset, sizeof(m_transfer) - m_offset};
    alignas(cmsghdr) std::byte control[CMSG_SPACE(sizeof(int))]{};
    msghdr message{};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    if (!m_rights_sent)
    {
        message.msg_control = control;
        message.msg_controllen = sizeof(control);
        auto* header = CMSG_FIRSTHDR(&message);
        header->cmsg_level = SOL_SOCKET;
        header->cmsg_type = SCM_RIGHTS;
        header->cmsg_len = CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(header), &m_memory, sizeof(m_memory));
    }
    const auto count = ::sendmsg(m_socket, &message, k_send_flags);
    if (count < 0)
    {
        return retryable(errno)
                   ? hosted_status::pending
                   : fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    if (count == 0)
    {
        return fail(hosted_status::peer_closed);
    }
    m_rights_sent = true;
    m_offset += static_cast<std::uint32_t>(count);
    if (m_offset == sizeof(m_transfer))
    {
        transition(hosted_state::ack_receive);
    }
    return hosted_status::pending;
}
hosted_status hosted_connection::receive_offer() noexcept
{
    iovec vector{m_transfer + m_offset, sizeof(m_transfer) - m_offset};
    alignas(cmsghdr) std::byte control[CMSG_SPACE(4 * sizeof(int))]{};
    msghdr message{};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    const auto count = ::recvmsg(m_socket, &message, 0);
    if (count < 0)
    {
        return retryable(errno)
                   ? hosted_status::pending
                   : fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    bool malformed = (message.msg_flags & (MSG_CTRUNC | MSG_TRUNC)) != 0;
    for (auto* header = CMSG_FIRSTHDR(&message); header != nullptr;
         header = CMSG_NXTHDR(&message, header))
    {
        if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS ||
            header->cmsg_len < CMSG_LEN(0))
        {
            malformed = true;
            continue;
        }
        const auto bytes = header->cmsg_len - CMSG_LEN(0);
        if (bytes % sizeof(int) != 0)
        {
            malformed = true;
        }
        for (std::size_t offset = 0; offset + sizeof(int) <= bytes; offset += sizeof(int))
        {
            int descriptor = -1;
            std::memcpy(&descriptor, CMSG_DATA(header) + offset, sizeof(descriptor));
            if (m_memory >= 0)
            {
                release(descriptor);
                malformed = true;
            }
            else
            {
                m_memory = descriptor;
                if (::fcntl(m_memory, F_SETFD, FD_CLOEXEC) != 0)
                {
                    malformed = true;
                }
            }
        }
    }
    if (malformed)
    {
        return fail(hosted_status::protocol_error);
    }
    if (count == 0)
    {
        return fail(hosted_status::peer_closed);
    }
    m_offset += static_cast<std::uint32_t>(count);
    if (m_offset != sizeof(m_transfer))
    {
        return hosted_status::pending;
    }
    if (m_memory < 0 || !parse_offer())
    {
        return fail(hosted_status::protocol_error);
    }
    m_mapping_size = mapping_size(m_capacity);
    std::size_t backing_size = m_mapping_size;
#if defined(__APPLE__)
    // Darwin reports page-rounded POSIX shm backing size through fstat.
    // The protocol and mapped lane layout still use the exact logical size.
    const long native_page = ::sysconf(_SC_PAGESIZE);
    if (native_page <= 0)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    const auto page = static_cast<std::size_t>(native_page);
    backing_size += (page - backing_size % page) % page;
#endif
    struct stat metadata{};
    if (::fstat(m_memory, &metadata) != 0 || metadata.st_size != static_cast<off_t>(backing_size))
    {
        return fail(hosted_status::protocol_error);
    }
    void* mapping =
        ::mmap(nullptr, m_mapping_size, PROT_READ | PROT_WRITE, MAP_SHARED, m_memory, 0);
    if (mapping == MAP_FAILED)
    {
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    m_mapping = static_cast<std::byte*>(mapping);
    const auto attached = attach_region(false);
    if (attached != hosted_status::ok)
    {
        return attached;
    }
    transition(hosted_state::ack_send);
    return hosted_status::pending;
}
hosted_status hosted_connection::progress(std::uint64_t now_ns) noexcept
{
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
        m_socket = ::accept(m_listener, nullptr, nullptr);
        if (m_socket < 0)
        {
            return retryable(errno)
                       ? hosted_status::pending
                       : fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
        }
        release(m_listener);
        if (!configure(m_socket))
        {
            return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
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
        if (m_connect_pending)
        {
            pollfd descriptor{m_socket, POLLOUT, 0};
            const int ready = ::poll(&descriptor, 1, 0);
            if (ready == 0 || (ready < 0 && retryable(errno)))
            {
                return hosted_status::pending;
            }
            if (ready < 0)
            {
                return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
            }
            int error = 0;
            socklen_t bytes = sizeof(error);
            if (::getsockopt(m_socket, SOL_SOCKET, SO_ERROR, &error, &bytes) != 0 || error != 0)
            {
                return fail(hosted_status::system_error,
                            static_cast<std::uint32_t>(error != 0 ? error : errno));
            }
        }
        else
        {
            sockaddr_un address{};
            address.sun_family = AF_UNIX;
            std::memcpy(address.sun_path, m_path, sizeof(m_path));
#if defined(__APPLE__)
            address.sun_len = static_cast<std::uint8_t>(sizeof(address));
#endif
            if (::connect(m_socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) !=
                0)
            {
                if (errno == EINPROGRESS || errno == EALREADY || errno == EINTR)
                {
                    m_connect_pending = true;
                    return hosted_status::pending;
                }
                return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
            }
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
        return send_offer();
    }
    if (m_state == hosted_state::offer_receive)
    {
        return receive_offer();
    }
    if (m_state == hosted_state::ack_send)
    {
        const auto count = ::send(m_socket, &k_ack, 1, k_send_flags);
        if (count < 0)
        {
            return retryable(errno)
                       ? hosted_status::pending
                       : fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
        }
        if (count != 1)
        {
            return fail(hosted_status::peer_closed);
        }
        transition(hosted_state::ready);
        return hosted_status::ok;
    }
    std::uint8_t byte{};
    const auto count = ::recv(m_socket, &byte, 1, m_state == hosted_state::ready ? MSG_PEEK : 0);
    if (count < 0)
    {
        if (retryable(errno))
        {
            return m_state == hosted_state::ready ? hosted_status::ok : hosted_status::pending;
        }
        return fail(hosted_status::system_error, static_cast<std::uint32_t>(errno));
    }
    if (count == 0)
    {
        if (m_state != hosted_state::ready)
        {
            return fail(hosted_status::peer_closed);
        }
        transition(hosted_state::peer_closed);
        return hosted_status::peer_closed;
    }
    if (m_state == hosted_state::ack_receive)
    {
        if (byte != k_ack)
        {
            return fail(hosted_status::protocol_error);
        }
        transition(hosted_state::ready);
    }
    return hosted_status::ok;
}
hosted_readiness hosted_connection::control() const noexcept
{
    if (m_state == hosted_state::listening)
    {
        return {m_listener, hosted_interest::readable};
    }
    if (m_state == hosted_state::closed || m_state == hosted_state::peer_closed)
    {
        return {};
    }
    return {m_socket, m_state == hosted_state::connecting || m_state == hosted_state::offer_send ||
                              m_state == hosted_state::ack_send
                          ? hosted_interest::writable
                          : hosted_interest::readable};
}
hosted_readiness hosted_connection::wake() const noexcept
{
    return m_state == hosted_state::ready || m_state == hosted_state::peer_closed
               ? hosted_readiness{m_socket, hosted_interest::readable}
               : hosted_readiness{};
}
hosted_status hosted_connection::notify_peer() noexcept
{
    if (m_state != hosted_state::ready)
    {
        return hosted_status::invalid_state;
    }
    ssize_t count;
    do
    {
        count = ::send(m_socket, &k_wake, 1, k_send_flags);
    } while (count < 0 && errno == EINTR);
    if (count == 1 || (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)))
    {
        return hosted_status::ok;
    }
    m_error = static_cast<std::uint32_t>(count < 0 ? errno : EIO);
    return hosted_status::system_error;
}
hosted_status hosted_connection::consume_wake() noexcept
{
    if (m_state == hosted_state::peer_closed)
    {
        return hosted_status::peer_closed;
    }
    if (m_state != hosted_state::ready)
    {
        return hosted_status::invalid_state;
    }
    std::uint8_t bytes[256]{};
    const auto count = ::recv(m_socket, bytes, sizeof(bytes), 0);
    if (count < 0)
    {
        if (retryable(errno))
        {
            return hosted_status::pending;
        }
        m_error = static_cast<std::uint32_t>(errno);
        return hosted_status::system_error;
    }
    if (count == 0)
    {
        transition(hosted_state::peer_closed);
        return hosted_status::peer_closed;
    }
    for (ssize_t i = 0; i < count; ++i)
    {
        if (bytes[i] != k_wake)
        {
            return fail(hosted_status::protocol_error);
        }
    }
    return hosted_status::ok;
}
} // namespace aether::transports

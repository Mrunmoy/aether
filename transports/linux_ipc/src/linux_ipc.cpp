// SPDX-License-Identifier: MIT
#include "aether/transports/linux_ipc.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>

namespace aether::transports
{
namespace
{
constexpr std::uint32_t k_max_capacity = 65536;
constexpr std::size_t k_offer_size = 24;
constexpr std::uint8_t k_ack = 0xa5;

bool valid_capacity(std::uint32_t capacity) noexcept
{
    return capacity != 0 && capacity <= k_max_capacity && (capacity & (capacity - 1)) == 0;
}
bool make_address(std::string_view name, sockaddr_un& address, socklen_t& length) noexcept
{
    if (name.empty() || name.size() >= sizeof(address.sun_path) ||
        name.find('\0') != std::string_view::npos)
    {
        return false;
    }
    address = {};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path + 1, name.data(), name.size());
    length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + name.size());
    return true;
}
bool retryable(int error) noexcept
{
    return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
}
void close_fd(int& fd) noexcept
{
    if (fd >= 0)
    {
        ::close(fd); // Linux releases fd even when close reports EINTR. Do not retry.
        fd = -1;
    }
}
void put(std::uint8_t* destination, std::uint64_t value, std::size_t size) noexcept
{
    for (std::size_t i = 0; i < size; ++i)
    {
        destination[i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}
std::uint64_t get(const std::uint8_t* source, std::size_t size) noexcept
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; ++i)
    {
        value |= static_cast<std::uint64_t>(source[i]) << (8 * i);
    }
    return value;
}
} // namespace

ipc_connection::~ipc_connection()
{
    close();
}
void ipc_connection::close() noexcept
{
    if (m_mapping != nullptr)
    {
        ::munmap(m_mapping, m_mapping_size);
        m_mapping = nullptr;
    }
    close_fd(m_control);
    close_fd(m_memory);
    close_fd(m_wake);
    close_fd(m_peer_wake);
    m_mapping_size = 0;
    m_generation = 0;
    m_capacity = 0;
    m_deadline = 0;
    m_state = ipc_state::closed;
    m_errno = 0;
    m_peer = {};
    m_connect_in_progress = false;
    m_retry_connect = false;
}
ipc_status ipc_connection::fail(ipc_status status, int error) noexcept
{
    close();
    m_errno = error;
    return status;
}
ipc_status ipc_connection::authorize_peer() noexcept
{
    ucred credentials{};
    socklen_t size = sizeof(credentials);
    if (::getsockopt(m_control, SOL_SOCKET, SO_PEERCRED, &credentials, &size) != 0)
    {
        return fail(ipc_status::system_error, errno);
    }
    if (size != sizeof(credentials) || credentials.pid <= 0 || credentials.uid != ::geteuid())
    {
        return fail(ipc_status::permission_denied);
    }
    m_peer = {credentials.pid, credentials.uid, credentials.gid};
    if (m_policy.authorize != nullptr && !m_policy.authorize(m_policy.context, m_peer))
    {
        return fail(ipc_status::permission_denied);
    }
    return ipc_status::ok;
}
ipc_status ipc_connection::start_connect(std::string_view name, std::uint32_t max_capacity,
                                         peer_policy policy, std::uint64_t deadline_ns) noexcept
{
    if (m_state != ipc_state::closed)
    {
        return ipc_status::invalid_state;
    }
    if (!valid_capacity(max_capacity) || deadline_ns == 0 ||
        !make_address(name, m_address, m_address_size))
    {
        return ipc_status::invalid_argument;
    }
    m_control = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (m_control < 0)
    {
        return fail(ipc_status::system_error, errno);
    }
    m_policy = policy;
    m_deadline = deadline_ns;
    m_max_capacity = max_capacity;
    m_state = ipc_state::connecting;
    return ipc_status::pending;
}
ipc_status ipc_connection::map_region(std::uint32_t capacity, std::uint64_t generation,
                                      bool server) noexcept
{
    const auto size = shared_region_size(capacity);
    if (size.status != shared_status::ok)
    {
        return fail(ipc_status::protocol_error);
    }
    const std::size_t stride = (size.bytes + k_shared_alignment - 1) & ~(k_shared_alignment - 1);
    m_mapping_size = stride * 2;
    struct stat metadata{};
    if (::fstat(m_memory, &metadata) != 0)
    {
        return fail(ipc_status::system_error, errno);
    }
    const int seals = ::fcntl(m_memory, F_GET_SEALS);
    if (metadata.st_size != static_cast<off_t>(m_mapping_size) || !S_ISREG(metadata.st_mode) ||
        seals < 0 || (seals & (F_SEAL_GROW | F_SEAL_SHRINK)) != (F_SEAL_GROW | F_SEAL_SHRINK))
    {
        return fail(ipc_status::protocol_error);
    }
    void* mapping =
        ::mmap(nullptr, m_mapping_size, PROT_READ | PROT_WRITE, MAP_SHARED, m_memory, 0);
    if (mapping == MAP_FAILED)
    {
        return fail(ipc_status::system_error, errno);
    }
    m_mapping = static_cast<std::byte*>(mapping);
    const std::span<std::byte> first{m_mapping, size.bytes};
    const std::span<std::byte> second{m_mapping + stride, size.bytes};
    if (server && (initialize_shared_region(first, capacity, generation) != shared_status::ok ||
                   initialize_shared_region(second, capacity, generation) != shared_status::ok))
    {
        return fail(ipc_status::protocol_error);
    }
    if (m_outgoing.attach(server ? first : second, generation) != shared_status::ok ||
        m_incoming.attach(server ? second : first, generation) != shared_status::ok)
    {
        return fail(ipc_status::protocol_error);
    }
    m_capacity = capacity;
    m_generation = generation;
    return ipc_status::ok;
}
ipc_status ipc_connection::create_region(ipc_channel_options options) noexcept
{
    const auto size = shared_region_size(options.capacity);
    const std::size_t stride = (size.bytes + k_shared_alignment - 1) & ~(k_shared_alignment - 1);
    m_memory = ::memfd_create("aether-ipc", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (m_memory < 0 || ::ftruncate(m_memory, static_cast<off_t>(stride * 2)) != 0 ||
        ::fcntl(m_memory, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) != 0)
    {
        return fail(ipc_status::system_error, errno);
    }
    m_wake = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    m_peer_wake = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (m_wake < 0 || m_peer_wake < 0)
    {
        return fail(ipc_status::system_error, errno);
    }
    return map_region(options.capacity, options.generation, true);
}
ipc_status ipc_connection::send_offer() noexcept
{
    std::uint8_t offer[k_offer_size]{'A', 'I', 'P', '2'};
    put(offer + 4, 1, 4);
    put(offer + 8, m_capacity, 4);
    put(offer + 16, m_generation, 8);
    iovec vector{offer, sizeof(offer)};
    alignas(cmsghdr) std::byte control[CMSG_SPACE(3 * sizeof(int))]{};
    msghdr message{};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    auto* header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(3 * sizeof(int));
    const int descriptors[3]{m_memory, m_peer_wake, m_wake};
    std::memcpy(CMSG_DATA(header), descriptors, sizeof(descriptors));
    const auto count = ::sendmsg(m_control, &message, MSG_NOSIGNAL);
    if (count < 0)
    {
        return retryable(errno) ? ipc_status::pending : fail(ipc_status::system_error, errno);
    }
    if (count != static_cast<ssize_t>(sizeof(offer)))
    {
        return fail(ipc_status::protocol_error);
    }
    m_state = ipc_state::ack_wait;
    return ipc_status::pending;
}
ipc_status ipc_connection::receive_offer() noexcept
{
    std::uint8_t offer[k_offer_size]{};
    iovec vector{offer, sizeof(offer)};
    alignas(cmsghdr) std::byte control[CMSG_SPACE(8 * sizeof(int))]{};
    msghdr message{};
    message.msg_iov = &vector;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    const auto count = ::recvmsg(m_control, &message, MSG_CMSG_CLOEXEC);
    if (count < 0)
    {
        return retryable(errno) ? ipc_status::pending : fail(ipc_status::system_error, errno);
    }
    int descriptors[8]{-1, -1, -1, -1, -1, -1, -1, -1};
    std::size_t descriptor_count = 0;
    bool invalid_control = false;
    for (auto* header = CMSG_FIRSTHDR(&message); header != nullptr;
         header = CMSG_NXTHDR(&message, header))
    {
        if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS ||
            header->cmsg_len < CMSG_LEN(0))
        {
            invalid_control = true;
            continue;
        }
        const auto bytes = header->cmsg_len - CMSG_LEN(0);
        if (bytes % sizeof(int) != 0)
        {
            invalid_control = true;
        }
        for (std::size_t offset = 0; offset + sizeof(int) <= bytes; offset += sizeof(int))
        {
            int fd = -1;
            std::memcpy(&fd, CMSG_DATA(header) + offset, sizeof(fd));
            if (descriptor_count < 8)
            {
                descriptors[descriptor_count++] = fd;
            }
            else
            {
                close_fd(fd);
                invalid_control = true;
            }
        }
    }
    const auto capacity = static_cast<std::uint32_t>(get(offer + 8, 4));
    const auto generation_value = get(offer + 16, 8);
    if (count != static_cast<ssize_t>(sizeof(offer)) || invalid_control ||
        (message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0 || descriptor_count != 3 ||
        std::memcmp(offer, "AIP2", 4) != 0 || get(offer + 4, 4) != 1 || get(offer + 12, 4) != 0 ||
        !valid_capacity(capacity) || capacity > m_max_capacity || generation_value == 0)
    {
        for (auto& fd : descriptors)
        {
            close_fd(fd);
        }
        return fail(count == 0 ? ipc_status::peer_closed : ipc_status::protocol_error);
    }
    m_memory = descriptors[0];
    m_wake = descriptors[1];
    m_peer_wake = descriptors[2];
    for (const int fd : {m_wake, m_peer_wake})
    {
        const int flags = ::fcntl(fd, F_GETFL);
        if (flags < 0 || (flags & O_NONBLOCK) == 0)
        {
            return fail(ipc_status::protocol_error);
        }
    }
    const auto mapped = map_region(capacity, generation_value, false);
    if (mapped != ipc_status::ok)
    {
        return mapped;
    }
    m_state = ipc_state::ack_pending;
    return ipc_status::pending;
}
ipc_status ipc_connection::progress(std::uint64_t now_ns) noexcept
{
    if (m_state == ipc_state::closed)
    {
        return ipc_status::invalid_state;
    }
    if (m_state == ipc_state::peer_closed)
    {
        return ipc_status::peer_closed;
    }
    if (m_state != ipc_state::ready && now_ns >= m_deadline)
    {
        return fail(ipc_status::timed_out);
    }
    if (m_state == ipc_state::connecting)
    {
        m_retry_connect = false;
        if (m_connect_in_progress)
        {
            pollfd descriptor{m_control, POLLOUT, 0};
            const int ready = ::poll(&descriptor, 1, 0);
            if (ready < 0)
            {
                return retryable(errno) ? ipc_status::pending
                                        : fail(ipc_status::system_error, errno);
            }
            if (ready == 0)
            {
                return ipc_status::pending;
            }
            int error = 0;
            socklen_t size = sizeof(error);
            if (::getsockopt(m_control, SOL_SOCKET, SO_ERROR, &error, &size) != 0)
            {
                return fail(ipc_status::system_error, errno);
            }
            if (error != 0)
            {
                return fail(ipc_status::system_error, error);
            }
        }
        else if (::connect(m_control, reinterpret_cast<const sockaddr*>(&m_address),
                           m_address_size) != 0)
        {
            if (errno == EINPROGRESS || errno == EALREADY)
            {
                m_connect_in_progress = true;
                return ipc_status::pending;
            }
            if (retryable(errno))
            {
                close_fd(m_control);
                m_control = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
                if (m_control < 0)
                {
                    return fail(ipc_status::system_error, errno);
                }
                m_retry_connect = true;
                return ipc_status::pending;
            }
            if (errno != EISCONN)
            {
                return fail(ipc_status::system_error, errno);
            }
        }
        const auto authorized = authorize_peer();
        if (authorized != ipc_status::ok)
        {
            return authorized;
        }
        m_state = ipc_state::offer_wait;
        return ipc_status::pending;
    }
    if (m_state == ipc_state::offer_pending)
    {
        return send_offer();
    }
    if (m_state == ipc_state::offer_wait)
    {
        return receive_offer();
    }
    if (m_state == ipc_state::ack_pending)
    {
        const auto count = ::send(m_control, &k_ack, 1, MSG_NOSIGNAL);
        if (count < 0)
        {
            return retryable(errno) ? ipc_status::pending : fail(ipc_status::system_error, errno);
        }
        if (count != 1)
        {
            return fail(ipc_status::protocol_error);
        }
        m_state = ipc_state::ready;
        return ipc_status::ok;
    }
    std::uint8_t acknowledgement[2]{};
    const auto count = ::recv(m_control, acknowledgement, sizeof(acknowledgement), MSG_DONTWAIT);
    if (count < 0)
    {
        if (retryable(errno))
        {
            return m_state == ipc_state::ready ? ipc_status::ok : ipc_status::pending;
        }
        return fail(ipc_status::system_error, errno);
    }
    if (count == 0)
    {
        if (m_state != ipc_state::ready)
        {
            return fail(ipc_status::peer_closed);
        }
        m_state = ipc_state::peer_closed; // Retain mapping for a final committed-data drain.
        return ipc_status::peer_closed;
    }
    if (m_state != ipc_state::ack_wait || count != 1 || acknowledgement[0] != k_ack)
    {
        return fail(ipc_status::protocol_error);
    }
    m_state = ipc_state::ready;
    return ipc_status::ok;
}
ipc_status ipc_connection::notify_peer() noexcept
{
    if (m_state != ipc_state::ready)
    {
        return m_state == ipc_state::peer_closed ? ipc_status::peer_closed
                                                 : ipc_status::invalid_state;
    }
    const std::uint64_t one = 1;
    // EINTR is retried: publication may already be committed and must get a wake.
    ssize_t count;
    do
    {
        count = ::write(m_peer_wake, &one, sizeof(one));
    } while (count < 0 && errno == EINTR);
    if (count == static_cast<ssize_t>(sizeof(one)) || (count < 0 && errno == EAGAIN))
    {
        return ipc_status::ok; // A saturated eventfd is already readable.
    }
    m_errno = count < 0 ? errno : EIO;
    return ipc_status::system_error;
}
ipc_status ipc_connection::consume_wake() noexcept
{
    if (m_state != ipc_state::ready && m_state != ipc_state::peer_closed)
    {
        return ipc_status::invalid_state;
    }
    std::uint64_t count = 0;
    const auto bytes = ::read(m_wake, &count, sizeof(count));
    if (bytes == static_cast<ssize_t>(sizeof(count)))
    {
        return ipc_status::ok;
    }
    if (bytes < 0 && retryable(errno))
    {
        return ipc_status::pending;
    }
    m_errno = bytes < 0 ? errno : EIO;
    return ipc_status::system_error;
}
ipc_send_result ipc_connection::send(std::uint32_t contract_id,
                                     std::span<const std::uint8_t> payload) noexcept
{
    const auto result = send_unnotified(contract_id, payload);
    return {result, result == shared_status::ok ? notify_peer() : ipc_status::ok};
}
shared_status ipc_connection::send_unnotified(std::uint32_t contract_id,
                                              std::span<const std::uint8_t> payload) noexcept
{
    if (m_state != ipc_state::ready)
    {
        return shared_status::closed;
    }
    return m_outgoing.send(contract_id, payload);
}
shared_receive_result ipc_connection::receive(std::span<std::uint8_t> output) noexcept
{
    if (m_state != ipc_state::ready && m_state != ipc_state::peer_closed)
    {
        return {shared_status::closed};
    }
    return m_incoming.receive(output);
}
ipc_send_result ipc_connection::shutdown_send() noexcept
{
    if (m_state != ipc_state::ready)
    {
        return {shared_status::closed, ipc_status::invalid_state};
    }
    const auto status = m_outgoing.shutdown();
    return {status, status == shared_status::ok ? notify_peer() : ipc_status::ok};
}
namespace
{
core::error sender_publish(ipc_connection& connection, std::uint64_t expected,
                           std::uint32_t contract, std::span<const std::uint8_t> payload,
                           ipc_wake_mode mode) noexcept
{
    if (expected != connection.generation())
    {
        return core::error::stale_generation;
    }
    const auto status = mode == ipc_wake_mode::caller_managed
                            ? connection.send_unnotified(contract, payload)
                            : connection.send(contract, payload).publication;
    switch (status)
    {
        case shared_status::ok: return core::error::ok;
        case shared_status::full: return core::error::full;
        case shared_status::closed: return core::error::closed;
        case shared_status::invalid_argument: return core::error::invalid_argument;
        case shared_status::insufficient_capacity: return core::error::insufficient_capacity;
        default: return core::error::transport_failure;
    }
}
} // namespace
core::message_sender ipc_connection::sender(ipc_wake_mode mode) noexcept
{
    const auto automatic = +[](void* context, std::uint64_t expected, std::uint32_t contract,
                               std::span<const std::uint8_t> payload) noexcept
    {
        return sender_publish(*static_cast<ipc_connection*>(context), expected, contract, payload,
                              ipc_wake_mode::on_publication);
    };
    const auto manual = +[](void* context, std::uint64_t expected, std::uint32_t contract,
                            std::span<const std::uint8_t> payload) noexcept
    {
        return sender_publish(*static_cast<ipc_connection*>(context), expected, contract, payload,
                              ipc_wake_mode::caller_managed);
    };
    return {this, [](void* context) noexcept
            { return static_cast<ipc_connection*>(context)->generation(); },
            mode == ipc_wake_mode::caller_managed ? manual : automatic};
}
ipc_state ipc_connection::state() const noexcept
{
    return m_state;
}
int ipc_connection::control_handle() const noexcept
{
    return m_control;
}
short ipc_connection::control_events() const noexcept
{
    switch (m_state)
    {
        case ipc_state::connecting: return m_retry_connect ? 0 : POLLOUT;
        case ipc_state::offer_pending:
        case ipc_state::ack_pending: return POLLOUT;
        case ipc_state::offer_wait:
        case ipc_state::ack_wait:
        case ipc_state::ready: return POLLIN;
        default: return 0;
    }
}
int ipc_connection::wake_handle() const noexcept
{
    return m_state == ipc_state::ready || m_state == ipc_state::peer_closed ? m_wake : -1;
}
int ipc_connection::last_errno() const noexcept
{
    return m_errno;
}
peer_identity ipc_connection::peer() const noexcept
{
    return m_peer;
}
std::uint64_t ipc_connection::generation() const noexcept
{
    return m_state == ipc_state::ready ? m_generation : 0;
}
ipc_listener::~ipc_listener()
{
    close();
}
void ipc_listener::close() noexcept
{
    close_fd(m_socket);
}
int ipc_listener::native_handle() const noexcept
{
    return m_socket;
}
int ipc_listener::last_errno() const noexcept
{
    return m_errno;
}
ipc_status ipc_listener::open(std::string_view name, int backlog) noexcept
{
    if (m_socket >= 0)
    {
        return ipc_status::invalid_state;
    }
    sockaddr_un address{};
    socklen_t size = 0;
    if (backlog <= 0 || !make_address(name, address, size))
    {
        return ipc_status::invalid_argument;
    }
    m_socket = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (m_socket < 0 || ::bind(m_socket, reinterpret_cast<const sockaddr*>(&address), size) != 0 ||
        ::listen(m_socket, backlog) != 0)
    {
        m_errno = errno;
        close();
        return ipc_status::system_error;
    }
    m_errno = 0;
    return ipc_status::ok;
}
ipc_status ipc_listener::accept(ipc_connection& destination, ipc_channel_options options,
                                peer_policy policy, std::uint64_t deadline_ns) noexcept
{
    if (m_socket < 0 || destination.m_state != ipc_state::closed)
    {
        return ipc_status::invalid_state;
    }
    if (!valid_capacity(options.capacity) || options.generation == 0 || deadline_ns == 0)
    {
        return ipc_status::invalid_argument;
    }
    const int fd = ::accept4(m_socket, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0)
    {
        m_errno = errno;
        return retryable(errno) ? ipc_status::pending : ipc_status::system_error;
    }
    destination.m_control = fd;
    destination.m_policy = policy;
    destination.m_deadline = deadline_ns;
    const auto authorized = destination.authorize_peer();
    if (authorized != ipc_status::ok)
    {
        return authorized;
    }
    const auto created = destination.create_region(options);
    if (created != ipc_status::ok)
    {
        return created;
    }
    destination.m_state = ipc_state::offer_pending;
    return ipc_status::pending;
}
} // namespace aether::transports

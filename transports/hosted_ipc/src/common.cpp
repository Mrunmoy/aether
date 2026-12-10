// SPDX-License-Identifier: MIT
#include "aether/transports/hosted_ipc.hpp"
#include "internal.hpp"

#include <cstdlib>
#include <cstring>

namespace aether::transports
{
hosted_connection::~hosted_connection()
{
    // An outstanding Windows OVERLAPPED operation may still reference this object.
    if (close() == hosted_status::pending)
    {
        std::abort();
    }
}
hosted_status hosted_connection::fail(hosted_status status, std::uint32_t error) noexcept
{
    const auto ignored = close();
    (void)ignored;
    m_error = error;
    return status;
}
void hosted_connection::prepare_offer() noexcept
{
    std::memset(m_transfer, 0, sizeof(m_transfer));
    std::memcpy(m_transfer, "AHI2", 4);
    detail::put(m_transfer + 4, 1, 4);
    detail::put(m_transfer + 8, m_capacity, 4);
    detail::put(m_transfer + 16, m_generation, 8);
    std::memcpy(m_transfer + 24, m_nonce, 16);
}
bool hosted_connection::parse_offer() noexcept
{
    const auto capacity = static_cast<std::uint32_t>(detail::get(m_transfer + 8, 4));
    const auto generation_value = detail::get(m_transfer + 16, 8);
    if (std::memcmp(m_transfer, "AHI2", 4) != 0 || detail::get(m_transfer + 4, 4) != 1 ||
        detail::get(m_transfer + 12, 4) != 0 || !detail::valid_capacity(capacity) ||
        capacity > m_maximum || generation_value == 0)
    {
        return false;
    }
    m_capacity = capacity;
    m_generation = generation_value;
    std::memcpy(m_nonce, m_transfer + 24, 16);
    return true;
}
hosted_status hosted_connection::attach_region(bool initialize) noexcept
{
    const auto size = shared_region_size(m_capacity);
    if (size.status != shared_status::ok)
    {
        return fail(hosted_status::protocol_error);
    }
    const auto stride = (size.bytes + k_shared_alignment - 1) & ~(k_shared_alignment - 1);
    if (m_mapping == nullptr || m_mapping_size != stride * 2)
    {
        return fail(hosted_status::protocol_error);
    }
    const std::span<std::byte> first{m_mapping, size.bytes};
    const std::span<std::byte> second{m_mapping + stride, size.bytes};
    if (initialize &&
        (initialize_shared_region(first, m_capacity, m_generation) != shared_status::ok ||
         initialize_shared_region(second, m_capacity, m_generation) != shared_status::ok))
    {
        return fail(hosted_status::protocol_error);
    }
    if (m_outgoing.attach(m_server ? first : second, m_generation) != shared_status::ok ||
        m_incoming.attach(m_server ? second : first, m_generation) != shared_status::ok)
    {
        return fail(hosted_status::protocol_error);
    }
    return hosted_status::ok;
}
hosted_state hosted_connection::state() const noexcept
{
    return m_state;
}
std::uint64_t hosted_connection::generation() const noexcept
{
    return m_state == hosted_state::ready ? m_generation : 0;
}
hosted_peer hosted_connection::peer() const noexcept
{
    return m_peer;
}
std::uint32_t hosted_connection::native_error() const noexcept
{
    return m_error;
}
shared_status hosted_connection::send_unnotified(std::uint32_t contract,
                                                 std::span<const std::uint8_t> payload) noexcept
{
    return m_state == hosted_state::ready ? m_outgoing.send(contract, payload)
                                          : shared_status::closed;
}
hosted_send_result hosted_connection::send(std::uint32_t contract,
                                           std::span<const std::uint8_t> payload) noexcept
{
    const auto result = send_unnotified(contract, payload);
    return {result, result == shared_status::ok ? notify_peer() : hosted_status::ok};
}
shared_receive_result hosted_connection::receive(std::span<std::uint8_t> output) noexcept
{
    if (m_state != hosted_state::ready && m_state != hosted_state::peer_closed)
    {
        return {shared_status::closed};
    }
    return m_incoming.receive(output);
}
hosted_send_result hosted_connection::shutdown_send() noexcept
{
    if (m_state != hosted_state::ready)
    {
        return {shared_status::closed, hosted_status::invalid_state};
    }
    const auto result = m_outgoing.shutdown();
    return {result, result == shared_status::ok ? notify_peer() : hosted_status::ok};
}
namespace
{
core::error publish(hosted_connection& connection, std::uint64_t expected, std::uint32_t contract,
                    std::span<const std::uint8_t> payload, hosted_wake mode) noexcept
{
    if (expected != connection.generation())
    {
        return core::error::stale_generation;
    }
    const auto result = mode == hosted_wake::caller_managed
                            ? connection.send_unnotified(contract, payload)
                            : connection.send(contract, payload).publication;
    switch (result)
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
core::message_sender hosted_connection::sender(hosted_wake mode) noexcept
{
    const auto automatic = +[](void* context, std::uint64_t expected, std::uint32_t contract,
                               std::span<const std::uint8_t> payload) noexcept
    {
        return publish(*static_cast<hosted_connection*>(context), expected, contract, payload,
                       hosted_wake::automatic);
    };
    const auto manual = +[](void* context, std::uint64_t expected, std::uint32_t contract,
                            std::span<const std::uint8_t> payload) noexcept
    {
        return publish(*static_cast<hosted_connection*>(context), expected, contract, payload,
                       hosted_wake::caller_managed);
    };
    return {this, [](void* context) noexcept
            { return static_cast<hosted_connection*>(context)->generation(); },
            mode == hosted_wake::caller_managed ? manual : automatic};
}
} // namespace aether::transports

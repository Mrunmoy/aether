// SPDX-License-Identifier: MIT
#pragma once

#include "aether/core/sender.hpp"
#include "aether/transports/shared_memory.hpp"

#include <sys/socket.h>
#include <sys/un.h>

#include <cstdint>
#include <string_view>

namespace aether::transports
{
enum class ipc_status
{
    ok,
    pending,
    invalid_argument,
    invalid_state,
    permission_denied,
    protocol_error,
    peer_closed,
    timed_out,
    system_error
};
enum class ipc_wake_mode
{
    on_publication,
    caller_managed
};
enum class ipc_state
{
    closed,
    connecting,
    offer_wait,
    offer_pending,
    ack_pending,
    ack_wait,
    ready,
    peer_closed
};
struct peer_identity
{
    std::int32_t pid{};
    std::uint32_t uid{};
    std::uint32_t gid{};
};
struct peer_policy
{
    void* context{};
    /// Optional additional restriction, invoked after same-effective-UID check.
    /// Must not throw or reenter this connection/listener.
    bool (*authorize)(void*, peer_identity) noexcept {};
};
struct ipc_channel_options
{
    std::uint32_t capacity{16};
    /// Caller must never reuse a generation while old session handles survive.
    std::uint64_t generation{};
};
struct ipc_send_result
{
    /// ok means committed: NEVER retry because notification subsequently failed.
    shared_status publication;
    ipc_status notification;
};

/** Caller-driven Linux IPC: one bounded shared SPSC lane per direction, one
 * eventfd per endpoint, and a Unix SEQPACKET control socket for setup/liveness.
 * No internal thread, executor or staging message queue. All methods and close
 * require external serialization and quiescent borrowed handles/senders.
 */
class ipc_connection
{
public:
    ipc_connection() = default;
    ~ipc_connection();
    ipc_connection(const ipc_connection&) = delete;
    ipc_connection& operator=(const ipc_connection&) = delete;
    ipc_connection(ipc_connection&&) = delete;
    ipc_connection& operator=(ipc_connection&&) = delete;

    /// Linux abstract name (without leading NUL), at most 107 bytes, no NULs.
    /// deadline_ns is absolute in caller's monotonic clock domain, nonzero.
    /// max_capacity bounds the offer before any mapping; maximum is 65536.
    [[nodiscard]] ipc_status start_connect(std::string_view name, std::uint32_t max_capacity,
                                           peer_policy policy, std::uint64_t deadline_ns) noexcept;
    /// One bounded state-machine step. Caller supplies monotonic time and drives
    /// progress on control readiness or its deadline timer. No internal waits.
    [[nodiscard]] ipc_status progress(std::uint64_t now_ns) noexcept;
    /// Idempotent local cleanup, discards unread local access; not a drain barrier.
    void close() noexcept;
    [[nodiscard]] ipc_state state() const noexcept;
    [[nodiscard]] int control_handle() const noexcept;
    /// Zero while connecting means backlog retry: exclude this fd from polling
    /// until a caller timer invokes progress again (avoid unconnected POLLHUP spin).
    [[nodiscard]] short control_events() const noexcept;
    [[nodiscard]] int wake_handle() const noexcept;
    [[nodiscard]] int last_errno() const noexcept;
    [[nodiscard]] peer_identity peer() const noexcept;
    [[nodiscard]] std::uint64_t generation() const noexcept;

    [[nodiscard]] ipc_send_result send(std::uint32_t contract_id,
                                       std::span<const std::uint8_t> payload) noexcept;
    /// Explicit batching: publish directly without a syscall. After ANY accepted
    /// message, caller must notify_peer before returning to wait, including on
    /// partial-batch/full/error exit. Never suppress wake using an empty snapshot.
    [[nodiscard]] shared_status send_unnotified(std::uint32_t contract_id,
                                                std::span<const std::uint8_t> payload) noexcept;
    [[nodiscard]] shared_receive_result receive(std::span<std::uint8_t> output) noexcept;
    /// Drain wake FIRST, then receive to empty and retry blocked sends. One read
    /// coalesces notifications; pending means already empty, not an error.
    [[nodiscard]] ipc_status consume_wake() noexcept;
    /// Explicit batched space-available/application wake; no payload queue.
    [[nodiscard]] ipc_status notify_peer() noexcept;
    /// Close producer lane after final send, then wake peer. Existing data drains.
    [[nodiscard]] ipc_send_result shutdown_send() noexcept;
    /// Core sender publishes directly into the shared lane and signals eventfd.
    /// A committed publication returns ok even if wake fails; inspect last_errno
    /// and drive progress/liveness. The sender borrows this object's lifetime.
    /// caller_managed inherits send_unnotified's mandatory end-of-batch wake.
    [[nodiscard]] core::message_sender
    sender(ipc_wake_mode mode = ipc_wake_mode::on_publication) noexcept;

private:
    friend class ipc_listener;
    [[nodiscard]] ipc_status fail(ipc_status status, int error = 0) noexcept;
    [[nodiscard]] ipc_status authorize_peer() noexcept;
    [[nodiscard]] ipc_status create_region(ipc_channel_options options) noexcept;
    [[nodiscard]] ipc_status map_region(std::uint32_t capacity, std::uint64_t generation,
                                        bool server) noexcept;
    [[nodiscard]] ipc_status send_offer() noexcept;
    [[nodiscard]] ipc_status receive_offer() noexcept;
    int m_control{-1};
    int m_memory{-1};
    int m_wake{-1};
    int m_peer_wake{-1};
    std::byte* m_mapping{};
    std::size_t m_mapping_size{};
    std::uint32_t m_capacity{};
    std::uint32_t m_max_capacity{};
    std::uint64_t m_generation{};
    std::uint64_t m_deadline{};
    ipc_state m_state{ipc_state::closed};
    int m_errno{};
    bool m_connect_in_progress{};
    bool m_retry_connect{};
    sockaddr_un m_address{};
    socklen_t m_address_size{};
    peer_policy m_policy{};
    peer_identity m_peer{};
    shared_channel m_outgoing;
    shared_channel m_incoming;
};

class ipc_listener
{
public:
    ipc_listener() = default;
    ~ipc_listener();
    ipc_listener(const ipc_listener&) = delete;
    ipc_listener& operator=(const ipc_listener&) = delete;
    [[nodiscard]] ipc_status open(std::string_view abstract_name, int backlog = 16) noexcept;
    /// Accept at most one connection; pending leaves destination untouched.
    /// Destination must be closed. Setup allocates bounded kernel resources,
    /// but no application heap or communication staging queues.
    [[nodiscard]] ipc_status accept(ipc_connection& destination, ipc_channel_options options,
                                    peer_policy policy, std::uint64_t deadline_ns) noexcept;
    void close() noexcept;
    [[nodiscard]] int native_handle() const noexcept;
    [[nodiscard]] int last_errno() const noexcept;

private:
    int m_socket{-1};
    int m_errno{};
};
} // namespace aether::transports

// SPDX-License-Identifier: MIT
#pragma once
#include "aether/core/sender.hpp"
#include "aether/transports/shared_memory.hpp"

#include <cstdint>
#include <string_view>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace aether::transports
{
enum class hosted_status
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
enum class hosted_state
{
    closed,
    listening,
    connecting,
    offer_send,
    offer_receive,
    ack_send,
    ack_receive,
    ready,
    peer_closed,
    closing
};
enum class hosted_interest
{
    none,
    readable,
    writable,
    signaled
};
enum class hosted_wake
{
    automatic,
    caller_managed
};
struct hosted_readiness
{
    /// Borrowed fd on POSIX, HANDLE encoded as intptr_t on Windows; -1 absent.
    std::intptr_t handle{-1};
    hosted_interest interest{hosted_interest::none};
};
struct hosted_peer
{
    std::uint64_t process_id{};
    /// POSIX UID/GID; zero on Windows, where same-token-user SID is checked.
    std::uint64_t user_id{};
    std::uint64_t group_id{};
};
struct hosted_policy
{
    void* context{};
    /// Additional restriction after mandatory same-user check; no reentry/throw.
    bool (*authorize)(void*, hosted_peer) noexcept {};
};
struct hosted_options
{
    std::uint32_t capacity{8};
    /// Nonzero session identity; caller prevents reuse while stale handles exist.
    std::uint64_t generation{};
};
struct hosted_send_result
{
    shared_status publication;
    hosted_status notification;
};

/** Caller-owned native session: one SPSC shared lane per direction. No executor,
 * receiver thread or payload staging queue. Serialize all calls externally.
 * Windows OVERLAPPED storage stays in this object: close() can return pending.
 * Drive progress() until closed before destruction; destruction with unfinished
 * cancellation fails fast instead of freeing kernel-referenced memory or waiting.
 */
class hosted_connection
{
public:
    hosted_connection() = default;
    ~hosted_connection();
    hosted_connection(const hosted_connection&) = delete;
    hosted_connection& operator=(const hosted_connection&) = delete;
    hosted_connection(hosted_connection&&) = delete;
    hosted_connection& operator=(hosted_connection&&) = delete;

    /// ASCII endpoint name [A-Za-z0-9_.-], 1..48 chars; single session per name.
    /// Server resources are created only after an authorized client connects.
    [[nodiscard]] hosted_status listen(std::string_view name, hosted_options options,
                                       hosted_policy policy, std::uint64_t deadline_ns) noexcept;
    [[nodiscard]] hosted_status connect(std::string_view name, std::uint32_t maximum_capacity,
                                        hosted_policy policy, std::uint64_t deadline_ns) noexcept;
    /// One resumable step, no blocking peer-I/O waits. Caller owns monotonic clock.
    [[nodiscard]] hosted_status progress(std::uint64_t now_ns) noexcept;
    /// Begin/reap local cancellation. pending means keep object alive and drive it.
    [[nodiscard]] hosted_status close() noexcept;
    [[nodiscard]] hosted_state state() const noexcept;
    [[nodiscard]] hosted_readiness control() const noexcept;
    [[nodiscard]] hosted_readiness wake() const noexcept;
    [[nodiscard]] std::uint64_t generation() const noexcept;
    [[nodiscard]] hosted_peer peer() const noexcept;
    [[nodiscard]] std::uint32_t native_error() const noexcept;
    [[nodiscard]] hosted_send_result send(std::uint32_t contract,
                                          std::span<const std::uint8_t> payload) noexcept;
    /// After any accepted batch, including partial/full/error exit, notify_peer
    /// before waiting. Never suppress wake based on an empty/nonempty snapshot.
    [[nodiscard]] shared_status send_unnotified(std::uint32_t contract,
                                                std::span<const std::uint8_t> payload) noexcept;
    [[nodiscard]] shared_receive_result receive(std::span<std::uint8_t> output) noexcept;
    /// Consume/reset native wake BEFORE draining shared data/retrying sends.
    [[nodiscard]] hosted_status consume_wake() noexcept;
    [[nodiscard]] hosted_status notify_peer() noexcept;
    [[nodiscard]] hosted_send_result shutdown_send() noexcept;
    [[nodiscard]] core::message_sender sender(hosted_wake mode = hosted_wake::automatic) noexcept;

private:
    [[nodiscard]] hosted_status fail(hosted_status status, std::uint32_t error = 0) noexcept;
    [[nodiscard]] hosted_status authorize_peer() noexcept;
    [[nodiscard]] hosted_status create_region() noexcept;
    [[nodiscard]] hosted_status attach_region(bool initialize) noexcept;
    void prepare_offer() noexcept;
    [[nodiscard]] bool parse_offer() noexcept;
    void transition(hosted_state next) noexcept;
#if defined(_WIN32)
    [[nodiscard]] hosted_status transfer(bool writing, std::uint32_t size) noexcept;
    [[nodiscard]] hosted_status open_region() noexcept;
    [[nodiscard]] hosted_status arm_liveness() noexcept;
    HANDLE m_pipe{INVALID_HANDLE_VALUE};
    HANDLE m_memory{};
    HANDLE m_wake{};
    HANDLE m_peer_wake{};
    HANDLE m_peer_process{};
    OVERLAPPED m_io{};
    bool m_io_active{};
#else
    [[nodiscard]] hosted_status send_offer() noexcept;
    [[nodiscard]] hosted_status receive_offer() noexcept;
    int m_listener{-1};
    int m_lock{-1};
    int m_socket{-1};
    int m_memory{-1};
    bool m_rights_sent{};
    bool m_connect_pending{};
    std::uint64_t m_path_device{};
    std::uint64_t m_path_inode{};
    char m_path[104]{};
#endif
    hosted_state m_state{hosted_state::closed};
    bool m_server{};
    std::uint32_t m_capacity{};
    std::uint32_t m_maximum{};
    std::uint64_t m_generation{};
    std::uint64_t m_deadline{};
    std::uint32_t m_error{};
    hosted_policy m_policy{};
    hosted_peer m_peer{};
    char m_name[49]{};
    std::byte* m_mapping{};
    std::size_t m_mapping_size{};
    std::uint8_t m_transfer[40]{};
    std::uint32_t m_offset{};
    std::uint8_t m_nonce[16]{};
    shared_channel m_outgoing;
    shared_channel m_incoming;
};
} // namespace aether::transports

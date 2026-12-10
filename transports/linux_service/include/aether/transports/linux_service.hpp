// SPDX-License-Identifier: MIT
#pragma once
#include "aether/core/rpc.hpp"
#include "aether/transports/linux_ipc.hpp"
namespace aether::transports
{
enum class service_status
{
    ok,
    invalid_argument,
    invalid_state,
    stopped,
    system_error,
    insufficient_results
};
enum class dispatch_status
{
    ok,
    unknown_contract,
    failed
};
struct service_reply
{
    dispatch_status status{dispatch_status::ok};
    std::uint32_t application_status{};
    std::size_t size{};
};
struct service_peer
{
    std::size_t slot{};
    std::uint64_t generation{};
    peer_identity identity{};
};
struct service_handler
{
    void *context{};
    /// Synchronous bounded callback, no reentry/throws/retained views. Execute once.
    service_reply (*request)(void *, service_peer, std::uint32_t contract,
                             std::span<const std::uint8_t>, std::span<std::uint8_t>) noexcept {};
};
struct service_options
{
    std::size_t max_clients{}; // Nonzero, no larger than caller slot count.
    std::uint32_t channel_capacity{16};
    std::uint64_t handshake_timeout_ns{5000000000ULL};
    bool restrict_uid{};
    std::uint32_t allowed_uid{};
    peer_policy additional_policy{};
};
/// Exclusive caller storage; service must be destroyed before storage. No copying.
class service_slot
{
  public:
    service_slot() = default;
    service_slot(const service_slot &) = delete;
    service_slot &operator=(const service_slot &) = delete;

  private:
    friend class linux_service;
    ipc_connection connection;
    core::request_key request{};
    std::uint32_t contract{}, remote_status{};
    std::uint8_t response[core::k_rpc_response_capacity]{};
    std::size_t response_size{};
    bool active{}, pending{}, shutdown_sent{};
};
struct service_counts
{
    std::uint64_t accepted{}, disconnected{}, handshake_rejected{}, requests{}, malformed{},
        unknown_contract{};
    std::uint64_t responses_sent{}, responses_abandoned{}, response_backpressure{}, forced_closes{};
};
struct service_progress
{
    service_status status{service_status::ok};
    std::size_t sessions{}, requests{};
};
struct service_session_view
{
    bool active{};
    std::uint64_t generation{};
    ipc_state state{ipc_state::closed};
    int control{-1}, wake{-1};
    short events{};
};
struct broadcast_delivery
{
    service_peer peer{};
    shared_status publication{shared_status::invalid_argument};
    ipc_status notification{ipc_status::pending};
    bool matched{};
};
struct broadcast_result
{
    service_status status{service_status::ok};
    std::size_t matched{}, delivered{}, rejected{};
};
/** Caller-driven bounded Linux service. Caller supplies immutable disjoint RPC and
 * notification contract lists (full uint32, nonzero), exclusive slots and handler
 * state. No threads, event loop or message staging queues. Each slot retains ONE
 * prepared response when its shared TX lane is full. All methods/callbacks require
 * external serialization and quiescent borrowed native handles on close.
 */
class linux_service
{
  public:
    linux_service(std::span<service_slot>, std::span<const std::uint32_t> request_contracts,
                  std::span<const std::uint32_t> notification_contracts, service_handler,
                  service_options) noexcept;
    ~linux_service();
    linux_service(const linux_service &) = delete;
    linux_service &operator=(const linux_service &) = delete;
    [[nodiscard]] service_status start(std::string_view name,
                                       std::uint64_t first_generation) noexcept;
    /// At most one accept attempt, session_budget state steps and request_budget handlers.
    [[nodiscard]] service_progress progress(std::uint64_t now_ns, std::size_t session_budget,
                                            std::size_t request_budget) noexcept;
    [[nodiscard]] service_status set_max_clients(std::size_t limit) noexcept;
    /// Close listener and stop new dispatch. Retained responses drain; producer
    /// shutdown lets peers drain accepted TX and close. Deadline forcibly closes
    /// remaining sessions. Caller must continue progress until stopped().
    [[nodiscard]] service_status stop(std::uint64_t now_ns, std::uint64_t deadline_ns) noexcept;
    [[nodiscard]] broadcast_result broadcast(std::uint32_t contract,
                                             std::span<const std::uint8_t> payload,
                                             std::span<broadcast_delivery> results) noexcept;
    [[nodiscard]] int listener_handle() const noexcept;
    [[nodiscard]] service_session_view session(std::size_t index) const noexcept;
    [[nodiscard]] std::size_t active_clients() const noexcept;
    [[nodiscard]] bool stopped() const noexcept;
    [[nodiscard]] service_counts counts() const noexcept;

  private:
    [[nodiscard]] bool routed(std::span<const std::uint32_t>, std::uint32_t) const noexcept;
    void close(service_slot &, bool forced) noexcept;
    void flush(service_slot &) noexcept;
    std::span<service_slot> m_slots;
    std::span<const std::uint32_t> m_requests, m_notifications;
    service_handler m_handler;
    service_options m_options;
    ipc_listener m_listener;
    service_counts m_counts{};
    std::size_t m_active{}, m_cursor{};
    std::uint64_t m_next_generation{}, m_last_generation{}, m_now{}, m_stop_deadline{};
    bool m_valid{}, m_running{}, m_draining{}, m_exhausted{};
};
} // namespace aether::transports

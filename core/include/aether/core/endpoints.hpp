// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace aether::core
{
/// Registration and native-readiness operation outcomes.
enum class endpoint_status
{
    ok,
    invalid_argument,
    full,
    permission_denied,
    notification_failed,
    stale_handle,
    generation_exhausted
};

/// Identity scoped to one endpoint_registry and its storage lifetime.
struct endpoint_handle
{
    std::size_t index{};
    std::uint64_t generation{};
};

/// Actions whose permission is decided by the injected platform.
enum class endpoint_operation
{
    register_endpoint,
    unregister_endpoint,
    notify,
    acknowledge,
    observe
};

/** Synchronous, non-owning platform callbacks.
 * The context must outlive the registry. Callbacks must not reenter this
 * registry, invalidate its storage, throw, or retain references to arguments.
 * authorize authenticates caller/owner using platform-owned context; supplied
 * integer identities alone do not establish authority. notify delivers a
 * payload-free readiness signal and returns an explicit delivery outcome.
 */
struct endpoint_platform
{
    void* context{};
    endpoint_status (*authorize)(void* context, std::uint64_t caller, std::uint64_t owner,
                                 endpoint_operation operation) noexcept {};
    endpoint_status (*notify)(void* context, endpoint_handle endpoint) noexcept {};
};

/// Caller-owned entry. Its internal state is exclusive to one registry.
class endpoint_entry
{
public:
    endpoint_entry() = default;
    endpoint_entry(const endpoint_entry&) = delete;
    endpoint_entry& operator=(const endpoint_entry&) = delete;

private:
    friend class endpoint_registry;
    std::uint64_t m_generation{};
    std::uint64_t m_owner{};
    bool m_active{};
    bool m_ready{};
    bool m_signalled{};
};

/// Handle is meaningful only when status is ok.
struct registration_result
{
    endpoint_status status;
    endpoint_handle handle{};
};

/// Readiness is meaningful only when status is ok.
struct readiness_result
{
    endpoint_status status;
    bool ready{};
};

/** Bounded endpoint registration and coalesced native readiness.
 * All operations, queries, and destruction require caller serialization.
 * The registry owns no storage, threads, locks, or event executor. Registration
 * scans at most capacity entries; other operations perform constant local
 * work. Callback execution bounds are the platform's responsibility.
 */
class endpoint_registry
{
public:
    /// Entries and callback context must outlive the registry; both callbacks are required.
    endpoint_registry(std::span<endpoint_entry> entries, endpoint_platform platform) noexcept;
    endpoint_registry(const endpoint_registry&) = delete;
    endpoint_registry& operator=(const endpoint_registry&) = delete;
    endpoint_registry(endpoint_registry&&) = delete;
    endpoint_registry& operator=(endpoint_registry&&) = delete;

    /// Register an owner identity after platform authorization; generation never wraps.
    [[nodiscard]] registration_result register_endpoint(std::uint64_t caller,
                                                        std::uint64_t owner) noexcept;
    /// Remove the endpoint, cancelling any coalesced readiness. Invalidates its handle.
    [[nodiscard]] endpoint_status unregister_endpoint(std::uint64_t caller,
                                                      endpoint_handle endpoint) noexcept;
    /// Mark ready and signal once per acknowledgement cycle; retry failed signals.
    [[nodiscard]] endpoint_status notify(std::uint64_t caller, endpoint_handle endpoint) noexcept;
    /// Clear readiness before draining the represented condition. Producer changes
    /// and notify must share serialization with consumer operations. Before sleeping,
    /// atomically recheck the condition and arm waiting through platform mechanisms.
    /// This registry alone does not implement a lost-wakeup prevention protocol.
    [[nodiscard]] endpoint_status acknowledge(std::uint64_t caller,
                                              endpoint_handle endpoint) noexcept;
    /// Observe readiness without clearing it or retrying native signal delivery.
    [[nodiscard]] readiness_result readiness(std::uint64_t caller,
                                             endpoint_handle endpoint) const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;

private:
    [[nodiscard]] endpoint_status validate_configuration() const noexcept;
    [[nodiscard]] endpoint_status authorize(std::uint64_t caller, endpoint_handle endpoint,
                                            endpoint_operation operation) const noexcept;

    std::span<endpoint_entry> m_entries;
    endpoint_platform m_platform;
};
} // namespace aether::core

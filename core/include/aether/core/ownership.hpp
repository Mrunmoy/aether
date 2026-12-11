// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace aether::core
{
enum class ownership_status
{
    ok,
    invalid_argument,
    full,
    stale_handle,
    permission_denied,
    producer_released,
    busy,
    reclaim_failed,
    generation_exhausted
};

/// Identity and range scoped to one ledger; never a process-local pointer.
struct buffer_descriptor
{
    std::uint32_t index{};
    std::uint64_t generation{};
    std::uint64_t offset{};
    std::uint64_t length{};
};

struct lease_handle
{
    std::uint32_t index{};
    std::uint64_t generation{};
};

enum class ownership_operation
{
    register_resource,
    borrow,
    release_producer,
    release_lease,
    retry_reclaim,
    transfer_producer,
    retire_borrower
};

/** Platform callbacks authenticate caller and authorize the complete operation.
 * borrower identifies the lease holder, or the new owner for transfer_producer
 * (the current owner for other producer operations). Transfer authorization sees
 * the candidate new-generation full descriptor. Its success commits the platform
 * permission/mapping transition; failure must preserve old identity and access. The
 * context owns resource mappings. Callbacks must not reenter, throw, retain
 * argument references, or invalidate ledger storage. reclaim returns ok only
 * after reclamation commits; failure must preserve the resource for retry.
 * Only authorize's ok grants permission. Every other authorization result is
 * normalized to permission_denied without changing ownership. In particular,
 * reclaim_failed is reserved for failed reclamation after reference retirement.
 */
struct ownership_platform
{
    void* context{};
    ownership_status (*authorize)(void*, std::uint64_t caller, std::uint64_t owner,
                                  std::uint64_t borrower, buffer_descriptor,
                                  ownership_operation) noexcept {};
    ownership_status (*reclaim)(void*, buffer_descriptor) noexcept {};
};

class resource_entry
{
public:
    resource_entry() = default;
    resource_entry(const resource_entry&) = delete;
    resource_entry& operator=(const resource_entry&) = delete;

private:
    friend class ownership_ledger;
    std::uint64_t m_generation{};
    std::uint64_t m_owner{};
    std::uint64_t m_size{};
    std::size_t m_leases{};
    bool m_active{};
    bool m_producer{};
};

class lease_entry
{
public:
    lease_entry() = default;
    lease_entry(const lease_entry&) = delete;
    lease_entry& operator=(const lease_entry&) = delete;

private:
    friend class ownership_ledger;
    std::uint64_t m_generation{};
    std::uint64_t m_borrower{};
    buffer_descriptor m_descriptor{};
    bool m_active{};
};

struct resource_result
{
    ownership_status status;
    buffer_descriptor descriptor{};
};
struct lease_result
{
    ownership_status status;
    lease_handle lease{};
};
struct ownership_counts
{
    std::size_t resources{};
    std::size_t producers{};
    std::size_t leases{};
    std::size_t pending_reclaims{};
};

struct borrower_retirement
{
    ownership_status status{ownership_status::ok};
    std::size_t matched{};
    std::size_t retired{};
    std::size_t denied{};
    std::size_t reclaim_failures{};
};

/** Bounded, serialized producer ownership and read-only borrowing ledger. Storage and platform
 * context must outlive the ledger and be exclusive to it. No allocator, mapper or lock. All
 * operations and actual producer/consumer/device access require external lifetime coordination.
 * Destruction does not revoke or reclaim resources.
 */
class ownership_ledger
{
public:
    ownership_ledger(std::span<resource_entry>, std::span<lease_entry>,
                     ownership_platform) noexcept;
    ownership_ledger(const ownership_ledger&) = delete;
    ownership_ledger& operator=(const ownership_ledger&) = delete;
    ownership_ledger(ownership_ledger&&) = delete;
    ownership_ledger& operator=(ownership_ledger&&) = delete;

    [[nodiscard]] resource_result register_resource(std::uint64_t caller, std::uint64_t owner,
                                                    std::uint64_t size) noexcept;
    /** Exclusively transfer a full resource with no outstanding leases.
     * Caller must first quiesce old producer/device access. On success the new
     * owner receives the sole producer reference and a new generation; the old
     * descriptor is stale. New owner access begins only after successful return.
     * Rejection preserves ledger ownership and invokes no reclaim callback.
     */
    [[nodiscard]] resource_result transfer_producer(std::uint64_t caller, std::uint64_t new_owner,
                                                    buffer_descriptor descriptor) noexcept;
    /// Retain a read-only range for borrower, while producer ownership is active.
    [[nodiscard]] lease_result borrow(std::uint64_t caller, std::uint64_t borrower,
                                      buffer_descriptor descriptor) noexcept;
    /// Caller must first stop all producer/device access. Full descriptor required.
    [[nodiscard]] ownership_status release_producer(std::uint64_t caller,
                                                    buffer_descriptor descriptor) noexcept;
    /// Caller must first end borrowed access, including in-flight device reads.
    /// reclaim_failed still retires this lease: use retry_reclaim, not release again.
    [[nodiscard]] ownership_status release_lease(std::uint64_t caller, lease_handle lease) noexcept;
    /** Retire remaining leases after platform-confirmed borrower/device quiescence.
     * Stop publication and drain its queued descriptors first. Authorization is
     * checked for each lease with operation retire_borrower; rejected leases stay
     * live. Other borrowers and producer references are never retired. Failure
     * reports partial progress; reclamation failures still retire their leases.
     * Borrower identity must not be reused until recovery is complete.
     */
    [[nodiscard]] borrower_retirement retire_borrower(std::uint64_t caller,
                                                      std::uint64_t borrower) noexcept;
    /// Retry only after producer release and all leases retired. Full descriptor required.
    [[nodiscard]] ownership_status retry_reclaim(std::uint64_t caller,
                                                 buffer_descriptor descriptor) noexcept;
    /// Scans bounded storage; diagnostic snapshot, not authorization or a memory fence.
    [[nodiscard]] ownership_counts counts() const noexcept;

private:
    [[nodiscard]] ownership_status configuration() const noexcept;
    [[nodiscard]] ownership_status validate(buffer_descriptor descriptor) const noexcept;
    [[nodiscard]] ownership_status reclaim(std::uint32_t index) noexcept;
    std::span<resource_entry> m_resources;
    std::span<lease_entry> m_leases;
    ownership_platform m_platform;
};
} // namespace aether::core

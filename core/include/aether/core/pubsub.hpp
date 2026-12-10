// SPDX-License-Identifier: MIT
#pragma once

#include "aether/core/channel.hpp"
#include "aether/core/ownership.hpp"
#include "aether/core/sender.hpp"

namespace aether::core
{
inline constexpr std::size_t k_publication_descriptor_size = 40;

struct publication_queue_state
{
    error status{error::invalid_argument};
    std::size_t pending{};
    std::size_t capacity{};
};

/** Non-owning exclusive subscription transport. Callbacks must be bounded,
 * non-reentrant and preserve sender's complete-publication contract. Context
 * identifies one queue and outlives the subscription. No aliased registrations.
 * Inspect runs on the producer side; receive requires exclusive consumer access.
 * Before publisher receive/unsubscribe takes over a remote consumer, the platform
 * must quiesce that consumer and its devices. This does not retire held leases.
 */
struct publication_queue
{
    message_sender sender{};
    void* context{};
    publication_queue_state (*inspect)(void*) noexcept {};
    receive_result (*receive)(void*, std::uint64_t, std::span<std::uint8_t>) noexcept {};
};

[[nodiscard]] publication_queue as_publication_queue(channel& queue) noexcept;

enum class publication_status
{
    ok,
    invalid_argument,
    full,
    stopped,
    stale_subscription,
    generation_exhausted,
    queue_in_use,
    insufficient_results,
    queue_rejected,
    ownership_rejected,
    cleanup_pending,
    reclaim_failed,
    malformed_descriptor
};

/// Local identity scoped to one publisher and its storage lifetime.
struct subscription_handle
{
    std::size_t index{};
    std::uint64_t generation{};
};

/// Exclusive caller storage. Channels and ledger must outlive all active entries.
class subscription_entry
{
public:
    subscription_entry() = default;
    subscription_entry(const subscription_entry&) = delete;
    subscription_entry& operator=(const subscription_entry&) = delete;

private:
    friend class publisher;
    publication_queue m_queue{};
    std::uint64_t m_channel_generation{};
    std::uint64_t m_generation{};
    std::uint64_t m_borrower{};
    std::uint32_t m_topic{};
    lease_handle m_cleanup_lease{};
    bool m_active{};
    bool m_draining{};
    bool m_cleanup_pending{};
};

struct subscription_result
{
    publication_status status;
    subscription_handle subscription{};
};

/// One result per matching subscription, in table order.
struct subscriber_delivery
{
    subscription_handle subscription{};
    publication_status status{publication_status::ok};
    error queue_status{error::ok};
    ownership_status ownership{ownership_status::ok};
};

/// Overall ok means all attempts were made; individual attempts can reject.
struct publication_result
{
    publication_status status;
    std::size_t matched{};
    std::size_t delivered{};
    std::size_t rejected{};
    std::size_t cleanup_pending{};
    std::size_t reclaim_failures{};
};

/// Successful receive hands this live lease to the consumer, who must release it.
struct received_publication
{
    publication_status status;
    buffer_descriptor descriptor{};
    lease_handle lease{};
    error queue_status{error::ok};
};

/// Decode syntax only. Mapping authorization, lease authenticity and bounds
/// against the actual shared resource remain the platform/ledger's responsibility.
[[nodiscard]] received_publication decode_publication(std::span<const std::uint8_t> bytes) noexcept;

/// Counts describe this call only; reclaim_failed means the lease was retired.
struct subscription_cleanup
{
    publication_status status;
    std::size_t dequeued{};
    std::size_t leases_released{};
    std::size_t reclaim_failures{};
    bool removed{};
    ownership_status ownership{ownership_status::ok};
    error queue_status{error::ok};
};

/** Brokerless reliable descriptor fan-out, serialized by its caller.
 * Each subscription uses an exclusive bounded publication queue. There is no shared
 * work-distribution queue and no payload data copy. Ledger authorization and
 * reclamation callbacks remain the platform boundary. Handles are local IDs,
 * not credentials. All operations and consumer access require lifetime control.
 */
class publisher
{
public:
    publisher(ownership_ledger& ledger, std::span<subscription_entry> entries) noexcept;
    publisher(const publisher&) = delete;
    publisher& operator=(const publisher&) = delete;
    publisher(publisher&&) = delete;
    publisher& operator=(publisher&&) = delete;

    /// Queue must be empty, usable, and exclusive until successful unsubscribe.
    [[nodiscard]] subscription_result subscribe(std::uint32_t topic, std::uint64_t borrower,
                                                channel& queue) noexcept;
    [[nodiscard]] subscription_result subscribe(std::uint32_t topic, std::uint64_t borrower,
                                                publication_queue queue) noexcept;
    /// Prevalidate output capacity before any borrow, send, or result write.
    [[nodiscard]] publication_result publish(std::uint64_t caller, std::uint32_t topic,
                                             buffer_descriptor descriptor,
                                             std::span<subscriber_delivery> results) noexcept;
    /// Transfer one queued lease to the consumer; no automatic release occurs.
    [[nodiscard]] received_publication receive(subscription_handle subscription) noexcept;
    /// Retry one retained rollback lease; failures preserve it for another retry.
    [[nodiscard]] subscription_cleanup retry_cleanup(std::uint64_t caller,
                                                     subscription_handle subscription) noexcept;
    /// Stop this subscription and release only queued leases. Retry on failure.
    [[nodiscard]] subscription_cleanup unsubscribe(std::uint64_t caller,
                                                   subscription_handle subscription) noexcept;
    /// Stop new registrations/publications; receive and explicit unsubscribe remain available.
    void shutdown() noexcept;

private:
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] subscription_entry* find(subscription_handle subscription) noexcept;
    [[nodiscard]] received_publication dequeue(subscription_entry& entry) noexcept;
    [[nodiscard]] ownership_status release_cleanup(std::uint64_t caller,
                                                   subscription_entry& entry) noexcept;

    ownership_ledger& m_ledger;
    std::span<subscription_entry> m_entries;
    bool m_stopped{};
};
} // namespace aether::core

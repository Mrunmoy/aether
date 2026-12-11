// SPDX-License-Identifier: MIT
#include "aether/core/pubsub.hpp"

#include <limits>

namespace aether::core
{
namespace
{
void encode(std::uint8_t* output, std::uint64_t value, std::size_t size) noexcept
{
    for (std::size_t i = 0; i < size; ++i)
    {
        output[i] = static_cast<std::uint8_t>(value & 0xffU);
        value >>= 8U;
    }
}

std::uint64_t decode(const std::uint8_t* input, std::size_t size) noexcept
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; ++i)
    {
        value |= static_cast<std::uint64_t>(input[i]) << (i * 8U);
    }
    return value;
}

void encode_delivery(std::uint8_t* bytes, buffer_descriptor descriptor, lease_handle lease) noexcept
{
    encode(bytes, descriptor.index, 4);
    encode(bytes + 4, descriptor.generation, 8);
    encode(bytes + 12, descriptor.offset, 8);
    encode(bytes + 20, descriptor.length, 8);
    encode(bytes + 28, lease.index, 4);
    encode(bytes + 32, lease.generation, 8);
}

bool retired(ownership_status status) noexcept
{
    return status == ownership_status::ok || status == ownership_status::reclaim_failed;
}
} // namespace

publication_queue as_publication_queue(channel& queue) noexcept
{
    return {as_sender(queue), &queue,
            [](void* context) noexcept
            {
                const auto& value = *static_cast<channel*>(context);
                return publication_queue_state{error::ok, value.pending(), value.capacity()};
            },
            [](void* context, std::uint64_t generation, std::span<std::uint8_t> bytes) noexcept
            { return static_cast<channel*>(context)->receive(generation, bytes); }};
}

publisher::publisher(ownership_ledger& ledger, std::span<subscription_entry> entries) noexcept
    : m_ledger(ledger)
    , m_entries(entries)
{
}

bool publisher::valid() const noexcept
{
    return !m_entries.empty() && m_entries.data() != nullptr;
}

subscription_entry* publisher::find(subscription_handle subscription) noexcept
{
    if (!valid() || subscription.index >= m_entries.size() || subscription.generation == 0)
    {
        return nullptr;
    }
    subscription_entry& entry = m_entries[subscription.index];
    return entry.m_active && entry.m_generation == subscription.generation ? &entry : nullptr;
}

subscription_result publisher::subscribe(std::uint32_t topic, std::uint64_t borrower,
                                         channel& queue) noexcept
{
    return subscribe(topic, borrower, as_publication_queue(queue));
}

subscription_result publisher::subscribe(std::uint32_t topic, std::uint64_t borrower,
                                         publication_queue queue) noexcept
{
    if (!valid() || !queue.sender.valid() || queue.context == nullptr || queue.inspect == nullptr ||
        queue.receive == nullptr || queue.sender.generation() == 0)
    {
        return {publication_status::invalid_argument};
    }
    const auto state = queue.inspect(queue.context);
    if (state.status != error::ok || state.capacity == 0 || state.pending != 0)
    {
        return {publication_status::invalid_argument};
    }
    if (m_stopped)
    {
        return {publication_status::stopped};
    }
    for (const subscription_entry& entry : m_entries)
    {
        if (entry.m_active && entry.m_queue.context == queue.context)
        {
            return {publication_status::queue_in_use};
        }
    }
    bool exhausted = false;
    for (std::size_t i = 0; i < m_entries.size(); ++i)
    {
        subscription_entry& entry = m_entries[i];
        if (entry.m_active)
        {
            continue;
        }
        if (entry.m_generation == std::numeric_limits<std::uint64_t>::max())
        {
            exhausted = true;
            continue;
        }
        ++entry.m_generation;
        entry.m_queue = queue;
        entry.m_channel_generation = queue.sender.generation();
        entry.m_borrower = borrower;
        entry.m_topic = topic;
        entry.m_active = true;
        entry.m_draining = false;
        entry.m_cleanup_pending = false;
        return {publication_status::ok, {i, entry.m_generation}};
    }
    return {exhausted ? publication_status::generation_exhausted : publication_status::full};
}

ownership_status publisher::release_cleanup(std::uint64_t caller,
                                            subscription_entry& entry) noexcept
{
    if (!entry.m_cleanup_pending)
    {
        return ownership_status::ok;
    }
    const ownership_status status = m_ledger.release_lease(caller, entry.m_cleanup_lease);
    if (retired(status))
    {
        entry.m_cleanup_pending = false;
    }
    return status;
}

publication_result publisher::publish(std::uint64_t caller, std::uint32_t topic,
                                      buffer_descriptor descriptor,
                                      std::span<subscriber_delivery> results) noexcept
{
    if (!valid() || (!results.empty() && results.data() == nullptr))
    {
        return {publication_status::invalid_argument};
    }
    if (m_stopped)
    {
        return {publication_status::stopped};
    }
    publication_result summary{publication_status::ok};
    for (const subscription_entry& entry : m_entries)
    {
        if (entry.m_active && !entry.m_draining && entry.m_topic == topic)
        {
            ++summary.matched;
        }
    }
    if (results.size() < summary.matched)
    {
        summary.status = publication_status::insufficient_results;
        return summary;
    }
    std::size_t result_index = 0;
    for (std::size_t i = 0; i < m_entries.size(); ++i)
    {
        subscription_entry& entry = m_entries[i];
        if (!entry.m_active || entry.m_draining || entry.m_topic != topic)
        {
            continue;
        }
        subscriber_delivery& result = results[result_index++];
        result = {{i, entry.m_generation}};
        const auto queue_state = entry.m_queue.inspect(entry.m_queue.context);
        if (entry.m_cleanup_pending)
        {
            result.status = publication_status::cleanup_pending;
            ++summary.cleanup_pending;
        }
        else if (entry.m_queue.sender.generation() != entry.m_channel_generation)
        {
            result.status = publication_status::queue_rejected;
            result.queue_status = error::stale_generation;
        }
        else if (queue_state.status != error::ok || queue_state.pending > queue_state.capacity)
        {
            result.status = publication_status::queue_rejected;
            result.queue_status =
                queue_state.status == error::ok ? error::transport_failure : queue_state.status;
        }
        else if (queue_state.pending == queue_state.capacity)
        {
            result.status = publication_status::queue_rejected;
            result.queue_status = error::full;
        }
        else
        {
            const lease_result borrowed = m_ledger.borrow(caller, entry.m_borrower, descriptor);
            if (borrowed.status != ownership_status::ok)
            {
                result.status = publication_status::ownership_rejected;
                result.ownership = borrowed.status;
            }
            else
            {
                std::uint8_t frame[k_publication_descriptor_size];
                encode_delivery(frame, descriptor, borrowed.lease);
                result.queue_status =
                    entry.m_queue.sender.send(entry.m_channel_generation, topic, frame);
                if (result.queue_status != error::ok)
                {
                    entry.m_cleanup_lease = borrowed.lease;
                    entry.m_cleanup_pending = true;
                    result.ownership = release_cleanup(caller, entry);
                    result.status = entry.m_cleanup_pending ? publication_status::cleanup_pending
                                                            : publication_status::queue_rejected;
                    summary.cleanup_pending += entry.m_cleanup_pending ? 1U : 0U;
                    summary.reclaim_failures +=
                        result.ownership == ownership_status::reclaim_failed ? 1U : 0U;
                }
            }
        }
        if (result.status == publication_status::ok)
        {
            ++summary.delivered;
        }
        else
        {
            ++summary.rejected;
        }
    }
    return summary;
}

received_publication publisher::dequeue(subscription_entry& entry) noexcept
{
    std::uint8_t frame[k_inline_capacity];
    const receive_result received =
        entry.m_queue.receive(entry.m_queue.context, entry.m_channel_generation, std::span(frame));
    if (received.status != error::ok)
    {
        return {publication_status::queue_rejected, {}, {}, received.status};
    }
    if (received.size != k_publication_descriptor_size || received.contract_id != entry.m_topic)
    {
        return {publication_status::malformed_descriptor};
    }
    return decode_publication({frame, received.size});
}

received_publication decode_publication(std::span<const std::uint8_t> bytes) noexcept
{
    if (bytes.size() != k_publication_descriptor_size || bytes.data() == nullptr)
    {
        return {publication_status::malformed_descriptor};
    }
    const auto* frame = bytes.data();
    const buffer_descriptor descriptor{static_cast<std::uint32_t>(decode(frame, 4)),
                                       decode(frame + 4, 8), decode(frame + 12, 8),
                                       decode(frame + 20, 8)};
    const lease_handle lease{static_cast<std::uint32_t>(decode(frame + 28, 4)),
                             decode(frame + 32, 8)};
    if (descriptor.generation == 0 || lease.generation == 0 ||
        descriptor.length > std::numeric_limits<std::uint64_t>::max() - descriptor.offset)
    {
        return {publication_status::malformed_descriptor};
    }
    return {publication_status::ok, descriptor, lease};
}

received_publication publisher::receive(subscription_handle subscription) noexcept
{
    subscription_entry* entry = find(subscription);
    if (entry == nullptr)
    {
        return {publication_status::stale_subscription};
    }
    if (entry->m_draining)
    {
        return {publication_status::stopped};
    }
    return dequeue(*entry);
}

subscription_cleanup publisher::retry_cleanup(std::uint64_t caller,
                                              subscription_handle subscription) noexcept
{
    subscription_entry* entry = find(subscription);
    if (entry == nullptr)
    {
        return {publication_status::stale_subscription};
    }
    subscription_cleanup result{publication_status::ok};
    if (!entry->m_cleanup_pending)
    {
        return result;
    }
    result.ownership = release_cleanup(caller, *entry);
    if (entry->m_cleanup_pending)
    {
        result.status = publication_status::cleanup_pending;
    }
    else
    {
        result.leases_released = 1;
        if (result.ownership == ownership_status::reclaim_failed)
        {
            result.status = publication_status::reclaim_failed;
            result.reclaim_failures = 1;
        }
    }
    return result;
}

subscription_cleanup publisher::unsubscribe(std::uint64_t caller,
                                            subscription_handle subscription) noexcept
{
    subscription_entry* entry = find(subscription);
    if (entry == nullptr)
    {
        return {publication_status::stale_subscription};
    }
    entry->m_draining = true;
    subscription_cleanup result = retry_cleanup(caller, subscription);
    if (entry->m_cleanup_pending)
    {
        return result;
    }
    const auto state = entry->m_queue.inspect(entry->m_queue.context);
    if (state.status != error::ok || state.pending > state.capacity)
    {
        result.status = publication_status::queue_rejected;
        result.queue_status = state.status == error::ok ? error::transport_failure : state.status;
        return result;
    }
    const std::size_t queued = state.pending;
    for (std::size_t i = 0; i < queued; ++i)
    {
        const received_publication received = dequeue(*entry);
        if (received.status != publication_status::ok)
        {
            result.status = received.status;
            result.queue_status = received.queue_status;
            return result;
        }
        ++result.dequeued;
        entry->m_cleanup_lease = received.lease;
        entry->m_cleanup_pending = true;
        const ownership_status released = release_cleanup(caller, *entry);
        if (!retired(released))
        {
            result.status = publication_status::cleanup_pending;
            result.ownership = released;
            return result;
        }
        ++result.leases_released;
        if (released == ownership_status::reclaim_failed)
        {
            result.status = publication_status::reclaim_failed;
            result.ownership = released;
            ++result.reclaim_failures;
        }
    }
    entry->m_active = false;
    result.removed = true;
    return result;
}

void publisher::shutdown() noexcept
{
    m_stopped = true;
}
} // namespace aether::core

// SPDX-License-Identifier: MIT
#include "aether/core/ownership.hpp"

#include <limits>

namespace aether::core
{
ownership_ledger::ownership_ledger(std::span<resource_entry> resources,
                                   std::span<lease_entry> leases,
                                   ownership_platform platform) noexcept
    : m_resources(resources)
    , m_leases(leases)
    , m_platform(platform)
{
}

ownership_status ownership_ledger::configuration() const noexcept
{
    if (m_resources.empty() || m_resources.data() == nullptr ||
        (!m_leases.empty() && m_leases.data() == nullptr) ||
        m_resources.size() > std::numeric_limits<std::uint32_t>::max() ||
        m_leases.size() > std::numeric_limits<std::uint32_t>::max() ||
        m_platform.authorize == nullptr || m_platform.reclaim == nullptr)
    {
        return ownership_status::invalid_argument;
    }
    return ownership_status::ok;
}

ownership_status ownership_ledger::validate(buffer_descriptor descriptor) const noexcept
{
    const auto status = configuration();
    if (status != ownership_status::ok)
    {
        return status;
    }
    if (descriptor.index >= m_resources.size())
    {
        return ownership_status::stale_handle;
    }
    const auto& resource = m_resources[descriptor.index];
    if (!resource.m_active || descriptor.generation != resource.m_generation)
    {
        return ownership_status::stale_handle;
    }
    if (descriptor.offset > resource.m_size ||
        descriptor.length > resource.m_size - descriptor.offset)
    {
        return ownership_status::invalid_argument;
    }
    return ownership_status::ok;
}

resource_result ownership_ledger::register_resource(std::uint64_t caller, std::uint64_t owner,
                                                    std::uint64_t size) noexcept
{
    const auto status = configuration();
    if (status != ownership_status::ok)
    {
        return {status};
    }
    bool exhausted = false;
    for (std::size_t i = 0; i < m_resources.size(); ++i)
    {
        auto& resource = m_resources[i];
        if (resource.m_active)
        {
            continue;
        }
        if (resource.m_generation == std::numeric_limits<std::uint64_t>::max())
        {
            exhausted = true;
            continue;
        }
        const buffer_descriptor descriptor{static_cast<std::uint32_t>(i), resource.m_generation + 1,
                                           0, size};
        const auto permission =
            m_platform.authorize(m_platform.context, caller, owner, owner, descriptor,
                                 ownership_operation::register_resource);
        if (permission != ownership_status::ok)
        {
            return {ownership_status::permission_denied};
        }
        resource.m_generation = descriptor.generation;
        resource.m_owner = owner;
        resource.m_size = size;
        resource.m_leases = 0;
        resource.m_producer = true;
        resource.m_active = true;
        return {ownership_status::ok, descriptor};
    }
    return {exhausted ? ownership_status::generation_exhausted : ownership_status::full};
}

resource_result ownership_ledger::transfer_producer(std::uint64_t caller, std::uint64_t new_owner,
                                                    buffer_descriptor descriptor) noexcept
{
    const auto status = validate(descriptor);
    if (status != ownership_status::ok)
    {
        return {status};
    }
    auto& resource = m_resources[descriptor.index];
    if (descriptor.offset != 0 || descriptor.length != resource.m_size)
    {
        return {ownership_status::invalid_argument};
    }
    if (!resource.m_producer)
    {
        return {ownership_status::producer_released};
    }
    if (resource.m_leases != 0)
    {
        return {ownership_status::busy};
    }
    if (resource.m_generation == std::numeric_limits<std::uint64_t>::max())
    {
        return {ownership_status::generation_exhausted};
    }
    const buffer_descriptor candidate{descriptor.index, resource.m_generation + 1, 0,
                                      resource.m_size};
    // No fallible local work may follow the platform's permission transition.
    const auto permission =
        m_platform.authorize(m_platform.context, caller, resource.m_owner, new_owner, candidate,
                             ownership_operation::transfer_producer);
    if (permission != ownership_status::ok)
    {
        return {ownership_status::permission_denied};
    }
    resource.m_owner = new_owner;
    resource.m_generation = candidate.generation;
    return {ownership_status::ok, candidate};
}

lease_result ownership_ledger::borrow(std::uint64_t caller, std::uint64_t borrower,
                                      buffer_descriptor descriptor) noexcept
{
    const auto status = validate(descriptor);
    if (status != ownership_status::ok)
    {
        return {status};
    }
    auto& resource = m_resources[descriptor.index];
    if (!resource.m_producer)
    {
        return {ownership_status::producer_released};
    }
    const auto permission = m_platform.authorize(m_platform.context, caller, resource.m_owner,
                                                 borrower, descriptor, ownership_operation::borrow);
    if (permission != ownership_status::ok)
    {
        return {ownership_status::permission_denied};
    }
    bool exhausted = false;
    for (std::size_t i = 0; i < m_leases.size(); ++i)
    {
        auto& lease = m_leases[i];
        if (lease.m_active)
        {
            continue;
        }
        if (lease.m_generation == std::numeric_limits<std::uint64_t>::max())
        {
            exhausted = true;
            continue;
        }
        ++lease.m_generation;
        lease.m_borrower = borrower;
        lease.m_descriptor = descriptor;
        lease.m_active = true;
        ++resource.m_leases;
        return {ownership_status::ok, {static_cast<std::uint32_t>(i), lease.m_generation}};
    }
    return {exhausted ? ownership_status::generation_exhausted : ownership_status::full};
}

ownership_status ownership_ledger::reclaim(std::uint32_t index) noexcept
{
    auto& resource = m_resources[index];
    if (resource.m_producer || resource.m_leases != 0)
    {
        return ownership_status::ok;
    }
    const auto status =
        m_platform.reclaim(m_platform.context, {index, resource.m_generation, 0, resource.m_size});
    if (status != ownership_status::ok)
    {
        return ownership_status::reclaim_failed;
    }
    resource.m_active = false;
    return ownership_status::ok;
}

ownership_status ownership_ledger::release_producer(std::uint64_t caller,
                                                    buffer_descriptor descriptor) noexcept
{
    const auto status = validate(descriptor);
    if (status != ownership_status::ok)
    {
        return status;
    }
    auto& resource = m_resources[descriptor.index];
    if (descriptor.offset != 0 || descriptor.length != resource.m_size)
    {
        return ownership_status::invalid_argument;
    }
    const auto permission =
        m_platform.authorize(m_platform.context, caller, resource.m_owner, resource.m_owner,
                             descriptor, ownership_operation::release_producer);
    if (permission != ownership_status::ok)
    {
        return ownership_status::permission_denied;
    }
    if (!resource.m_producer)
    {
        return ownership_status::producer_released;
    }
    resource.m_producer = false;
    return reclaim(descriptor.index);
}

ownership_status ownership_ledger::release_lease(std::uint64_t caller, lease_handle handle) noexcept
{
    const auto status = configuration();
    if (status != ownership_status::ok)
    {
        return status;
    }
    if (handle.index >= m_leases.size())
    {
        return ownership_status::stale_handle;
    }
    auto& lease = m_leases[handle.index];
    if (!lease.m_active || handle.generation != lease.m_generation)
    {
        return ownership_status::stale_handle;
    }
    auto& resource = m_resources[lease.m_descriptor.index];
    const auto permission =
        m_platform.authorize(m_platform.context, caller, resource.m_owner, lease.m_borrower,
                             lease.m_descriptor, ownership_operation::release_lease);
    if (permission != ownership_status::ok)
    {
        return ownership_status::permission_denied;
    }
    lease.m_active = false;
    --resource.m_leases;
    return reclaim(lease.m_descriptor.index);
}

borrower_retirement ownership_ledger::retire_borrower(std::uint64_t caller,
                                                      std::uint64_t borrower) noexcept
{
    borrower_retirement result{configuration()};
    if (result.status != ownership_status::ok)
    {
        return result;
    }
    for (auto& lease : m_leases)
    {
        if (!lease.m_active || lease.m_borrower != borrower)
        {
            continue;
        }
        ++result.matched;
        auto& resource = m_resources[lease.m_descriptor.index];
        const auto permission =
            m_platform.authorize(m_platform.context, caller, resource.m_owner, borrower,
                                 lease.m_descriptor, ownership_operation::retire_borrower);
        if (permission != ownership_status::ok)
        {
            ++result.denied;
            if (result.status == ownership_status::ok)
            {
                result.status = ownership_status::permission_denied;
            }
            continue;
        }
        // Only the platform can establish that all CPU/device access has ended.
        lease.m_active = false;
        --resource.m_leases;
        ++result.retired;
        const auto reclaimed = reclaim(lease.m_descriptor.index);
        if (reclaimed != ownership_status::ok)
        {
            ++result.reclaim_failures;
            if (result.status == ownership_status::ok)
            {
                result.status = reclaimed;
            }
        }
    }
    return result;
}

ownership_status ownership_ledger::retry_reclaim(std::uint64_t caller,
                                                 buffer_descriptor descriptor) noexcept
{
    const auto status = validate(descriptor);
    if (status != ownership_status::ok)
    {
        return status;
    }
    const auto& resource = m_resources[descriptor.index];
    if (descriptor.offset != 0 || descriptor.length != resource.m_size)
    {
        return ownership_status::invalid_argument;
    }
    const auto permission =
        m_platform.authorize(m_platform.context, caller, resource.m_owner, resource.m_owner,
                             descriptor, ownership_operation::retry_reclaim);
    if (permission != ownership_status::ok)
    {
        return ownership_status::permission_denied;
    }
    if (resource.m_producer || resource.m_leases != 0)
    {
        return ownership_status::busy;
    }
    return reclaim(descriptor.index);
}

ownership_counts ownership_ledger::counts() const noexcept
{
    ownership_counts result{};
    if (configuration() != ownership_status::ok)
    {
        return result;
    }
    for (const auto& resource : m_resources)
    {
        if (resource.m_active)
        {
            ++result.resources;
            result.producers += resource.m_producer ? 1U : 0U;
            result.leases += resource.m_leases;
            result.pending_reclaims += !resource.m_producer && resource.m_leases == 0 ? 1U : 0U;
        }
    }
    return result;
}
} // namespace aether::core

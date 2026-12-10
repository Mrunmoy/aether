// SPDX-License-Identifier: MIT
#include "aether/core/endpoints.hpp"

#include <limits>

namespace aether::core
{
endpoint_registry::endpoint_registry(std::span<endpoint_entry> entries,
                                     endpoint_platform platform) noexcept
    : m_entries(entries)
    , m_platform(platform)
{
}

endpoint_status endpoint_registry::validate_configuration() const noexcept
{
    if (m_entries.empty() || m_entries.data() == nullptr || m_platform.authorize == nullptr ||
        m_platform.notify == nullptr)
    {
        return endpoint_status::invalid_argument;
    }
    return endpoint_status::ok;
}

endpoint_status endpoint_registry::authorize(std::uint64_t caller, endpoint_handle endpoint,
                                             endpoint_operation operation) const noexcept
{
    const endpoint_status status = validate_configuration();
    if (status != endpoint_status::ok)
    {
        return status;
    }
    if (endpoint.index >= m_entries.size() || endpoint.generation == 0)
    {
        return endpoint_status::stale_handle;
    }
    const endpoint_entry& entry = m_entries[endpoint.index];
    if (!entry.m_active || entry.m_generation != endpoint.generation)
    {
        return endpoint_status::stale_handle;
    }
    return m_platform.authorize(m_platform.context, caller, entry.m_owner, operation);
}

registration_result endpoint_registry::register_endpoint(std::uint64_t caller,
                                                         std::uint64_t owner) noexcept
{
    const endpoint_status configuration = validate_configuration();
    if (configuration != endpoint_status::ok)
    {
        return {configuration};
    }
    const endpoint_status permission = m_platform.authorize(m_platform.context, caller, owner,
                                                            endpoint_operation::register_endpoint);
    if (permission != endpoint_status::ok)
    {
        return {permission};
    }
    bool exhausted = false;
    for (std::size_t index = 0; index < m_entries.size(); ++index)
    {
        endpoint_entry& entry = m_entries[index];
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
        entry.m_owner = owner;
        entry.m_ready = false;
        entry.m_signalled = false;
        entry.m_active = true;
        return {endpoint_status::ok, {index, entry.m_generation}};
    }
    return {exhausted ? endpoint_status::generation_exhausted : endpoint_status::full};
}

endpoint_status endpoint_registry::unregister_endpoint(std::uint64_t caller,
                                                       endpoint_handle endpoint) noexcept
{
    const endpoint_status status =
        authorize(caller, endpoint, endpoint_operation::unregister_endpoint);
    if (status != endpoint_status::ok)
    {
        return status;
    }
    endpoint_entry& entry = m_entries[endpoint.index];
    entry.m_active = false;
    entry.m_ready = false;
    entry.m_signalled = false;
    return endpoint_status::ok;
}

endpoint_status endpoint_registry::notify(std::uint64_t caller, endpoint_handle endpoint) noexcept
{
    const endpoint_status status = authorize(caller, endpoint, endpoint_operation::notify);
    if (status != endpoint_status::ok)
    {
        return status;
    }
    endpoint_entry& entry = m_entries[endpoint.index];
    entry.m_ready = true;
    if (entry.m_signalled)
    {
        return endpoint_status::ok;
    }
    // A native delivery failure does not erase the logical readiness condition.
    const endpoint_status delivered = m_platform.notify(m_platform.context, endpoint);
    if (delivered == endpoint_status::ok)
    {
        entry.m_signalled = true;
    }
    return delivered;
}

endpoint_status endpoint_registry::acknowledge(std::uint64_t caller,
                                               endpoint_handle endpoint) noexcept
{
    const endpoint_status status = authorize(caller, endpoint, endpoint_operation::acknowledge);
    if (status != endpoint_status::ok)
    {
        return status;
    }
    endpoint_entry& entry = m_entries[endpoint.index];
    entry.m_ready = false;
    entry.m_signalled = false;
    return endpoint_status::ok;
}

readiness_result endpoint_registry::readiness(std::uint64_t caller,
                                              endpoint_handle endpoint) const noexcept
{
    const endpoint_status status = authorize(caller, endpoint, endpoint_operation::observe);
    if (status != endpoint_status::ok)
    {
        return {status};
    }
    return {endpoint_status::ok, m_entries[endpoint.index].m_ready};
}

std::size_t endpoint_registry::capacity() const noexcept
{
    return m_entries.size();
}
} // namespace aether::core

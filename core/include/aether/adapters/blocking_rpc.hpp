// SPDX-License-Identifier: MIT
#pragma once
#include "aether/core/rpc.hpp"

namespace aether::adapters
{
enum class wait_result
{
    progressed,
    cancelled,
    transport_failed
};
struct blocking_driver
{
    void* context{};
    /// Must reject any context whose blocking would prevent response delivery.
    bool (*may_block)(void*) noexcept {};
    std::uint64_t (*monotonic_tick)(void*) noexcept {};
    /// Wait/drive one step, returning no later than the supplied absolute deadline.
    /// May dispatch responses into the tracker. No callback may throw or destroy
    /// the adapter, tracker or storage, or collect this call's completion. It must
    /// make progress or wait; recursive calls on this adapter are rejected.
    wait_result (*step)(void*, std::uint64_t deadline) noexcept {};
};
enum class blocking_status
{
    ok,
    invalid_argument,
    would_deadlock,
    deadline_expired,
    submission_rejected,
    driver_error,
    completion_retained
};
struct blocking_result
{
    blocking_status status;
    core::request_key key{};
    core::completion_result completion{core::rpc_status::invalid_argument};
    core::rpc_status rpc{core::rpc_status::ok};
};

/** Optional synchronous convenience above the asynchronous tracker.
 * Adds no queue, thread, clock or operating-system dependency. One externally
 * serialized adapter owns the blocking-call context; the driver owns actual
 * waiting and progress. A mandatory absolute deadline bounds waiting when the
 * driver honors its contract. Destruction performs no cleanup or waiting.
 */
class blocking_rpc
{
public:
    blocking_rpc(core::rpc_tracker& tracker, blocking_driver driver) noexcept
        : m_tracker(tracker)
        , m_driver(driver)
    {
    }
    blocking_rpc(const blocking_rpc&) = delete;
    blocking_rpc& operator=(const blocking_rpc&) = delete;

    /// Deadlock/argument/deadline rejection occurs before submitting anything.
    /// Every accepted request becomes terminal before return. If output is too
    /// small, its terminal completion remains in the tracker for take(key,...).
    [[nodiscard]] blocking_result call(std::uint32_t contract,
                                       std::span<const std::uint8_t> request,
                                       std::uint64_t deadline,
                                       std::span<std::uint8_t> response) noexcept
    {
        if (m_active)
            return {blocking_status::would_deadlock};
        if (!m_driver.may_block || !m_driver.monotonic_tick || !m_driver.step ||
            (!response.empty() && response.data() == nullptr))
            return {blocking_status::invalid_argument};
        m_active = true;
        struct reset
        {
            bool& active;
            ~reset()
            {
                active = false;
            }
        } guard{m_active};
        if (!m_driver.may_block(m_driver.context))
            return {blocking_status::would_deadlock};
        auto tick = m_driver.monotonic_tick(m_driver.context);
        if (tick >= deadline)
            return {blocking_status::deadline_expired};
        const auto initial = m_tracker.expire(tick);
        if (initial != core::rpc_status::ok)
            return {blocking_status::driver_error, {}, {}, initial};
        const auto submitted = m_tracker.submit(contract, request, {true, deadline});
        if (submitted.status != core::rpc_status::ok)
            return {blocking_status::submission_rejected, {}, {}, submitted.status};
        bool failed_driver = false;
        auto driver_error = core::rpc_status::ok;
        for (;;)
        {
            const auto state = m_tracker.poll(submitted.key);
            if (state.status != core::rpc_status::pending)
            {
                const auto collected = m_tracker.take(submitted.key, response);
                return {failed_driver ? blocking_status::driver_error
                        : collected.status == core::rpc_status::ok
                            ? blocking_status::ok
                            : blocking_status::completion_retained,
                        submitted.key, collected, failed_driver ? driver_error : collected.status};
            }
            const auto progress = m_driver.step(m_driver.context, deadline);
            if (progress == wait_result::transport_failed)
            {
                m_tracker.transport_failed();
            }
            else if (progress == wait_result::cancelled)
            {
                const auto cancelled = m_tracker.cancel(submitted.key);
                if (cancelled != core::rpc_status::ok)
                {
                    failed_driver = true;
                    driver_error = cancelled;
                }
            }
            const auto next_tick = m_driver.monotonic_tick(m_driver.context);
            const auto expired =
                next_tick < tick ? core::rpc_status::clock_regressed : m_tracker.expire(next_tick);
            if (expired != core::rpc_status::ok)
            {
                // A broken clock cannot provide a deadline guarantee. Retire only
                // this call; other requests remain owned by their asynchronous users.
                const auto cancelled = m_tracker.cancel(submitted.key);
                if (cancelled != core::rpc_status::ok)
                    return {blocking_status::driver_error, submitted.key, {}, cancelled};
                failed_driver = true;
                driver_error = expired;
            }
            tick = next_tick;
        }
    }

private:
    core::rpc_tracker& m_tracker;
    blocking_driver m_driver;
    bool m_active{};
};
} // namespace aether::adapters

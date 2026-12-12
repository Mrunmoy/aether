// SPDX-License-Identifier: MIT
#pragma once
#include <aeolus/core/critical_section.hpp>
#include <cstdlib>

// Single-threaded deterministic fixture only; no hardware ISR/concurrency claim.
inline aeolus::sync_ops current_sync_ops() noexcept
{
    static bool entered{};
    const auto enter = +[](void* context) noexcept -> std::uintptr_t
    {
        auto& locked = *static_cast<bool*>(context);
        if (locked)
            std::abort();
        locked = true;
        return 0;
    };
    const auto exit = +[](void* context, std::uintptr_t) noexcept
    {
        auto& locked = *static_cast<bool*>(context);
        if (!locked)
            std::abort();
        locked = false;
    };
    return {enter, exit, enter, exit, &entered};
}

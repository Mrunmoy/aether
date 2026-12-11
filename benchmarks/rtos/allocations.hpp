#pragma once
#include <cstdint>
struct allocation_snapshot
{
    std::uint64_t calls{}, frees{}, requested_bytes{};
};
allocation_snapshot allocations() noexcept;

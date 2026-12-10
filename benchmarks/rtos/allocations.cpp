// SPDX-License-Identifier: MIT
#include "allocations.hpp"
#include <atomic>
#include <cstddef>
#include <limits>
namespace
{
std::atomic<std::uint64_t> calls{}, frees{}, bytes{};
void record(std::size_t size) noexcept
{
    calls.fetch_add(1, std::memory_order_relaxed);
    bytes.fetch_add(size, std::memory_order_relaxed);
}
} // namespace
allocation_snapshot allocations() noexcept
{
    return {calls.load(std::memory_order_relaxed), frees.load(std::memory_order_relaxed),
            bytes.load(std::memory_order_relaxed)};
}
extern "C"
{
    void *__real_malloc(std::size_t);
    void *__real_calloc(std::size_t, std::size_t);
    void *__real_realloc(void *, std::size_t);
    void __real_free(void *);
    void *__real_aligned_alloc(std::size_t, std::size_t);
    int __real_posix_memalign(void **, std::size_t, std::size_t);
    void *__wrap_malloc(std::size_t size)
    {
        record(size);
        return __real_malloc(size);
    }
    void *__wrap_calloc(std::size_t count, std::size_t size)
    {
        record(count != 0 && size > std::numeric_limits<std::size_t>::max() / count ? 0
                                                                                    : count * size);
        return __real_calloc(count, size);
    }
    void *__wrap_realloc(void *pointer, std::size_t size)
    {
        record(size);
        return __real_realloc(pointer, size);
    }
    void __wrap_free(void *pointer)
    {
        if (pointer)
            frees.fetch_add(1, std::memory_order_relaxed);
        __real_free(pointer);
    }
    void *__wrap_aligned_alloc(std::size_t alignment, std::size_t size)
    {
        record(size);
        return __real_aligned_alloc(alignment, size);
    }
    int __wrap_posix_memalign(void **pointer, std::size_t alignment, std::size_t size)
    {
        record(size);
        return __real_posix_memalign(pointer, alignment, size);
    }
}

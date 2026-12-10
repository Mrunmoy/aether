// SPDX-License-Identifier: MIT
// Link only into qualification executables. Every intercepted allocation or
// deallocation is a failure, including operations outside the core under test.
#include <cstdlib>
#include <new>

void* operator new(std::size_t)
{
    std::abort();
}
void* operator new[](std::size_t)
{
    std::abort();
}
void* operator new(std::size_t, std::align_val_t)
{
    std::abort();
}
void* operator new[](std::size_t, std::align_val_t)
{
    std::abort();
}
void operator delete(void*) noexcept
{
    std::abort();
}
void operator delete[](void*) noexcept
{
    std::abort();
}
void operator delete(void*, std::size_t) noexcept
{
    std::abort();
}
void operator delete[](void*, std::size_t) noexcept
{
    std::abort();
}
void operator delete(void*, std::align_val_t) noexcept
{
    std::abort();
}
void operator delete[](void*, std::align_val_t) noexcept
{
    std::abort();
}
void operator delete(void*, std::size_t, std::align_val_t) noexcept
{
    std::abort();
}
void operator delete[](void*, std::size_t, std::align_val_t) noexcept
{
    std::abort();
}
extern "C" void* __wrap_malloc(std::size_t)
{
    std::abort();
}
extern "C" void* __wrap_calloc(std::size_t, std::size_t)
{
    std::abort();
}
extern "C" void* __wrap_realloc(void*, std::size_t)
{
    std::abort();
}
extern "C" void __wrap_free(void*)
{
    std::abort();
}
extern "C" void* __wrap_aligned_alloc(std::size_t, std::size_t)
{
    std::abort();
}
extern "C" int __wrap_posix_memalign(void**, std::size_t, std::size_t)
{
    std::abort();
}

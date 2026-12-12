// SPDX-License-Identifier: MIT
// DMA1 register sequence follows published Ouroboros v2.0.0 hardware fixture.
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>
#include <cstdint>
#include <cstring>
#include <ouroboros/cache_maintenance.hpp>
#include <ouroboros/spsc_queue.hpp>
#include <zephyr/kernel.h>
namespace
{
using ouroboros::status;
struct alignas(32) block
{
    std::uint8_t bytes[32];
};
using ring_type = ouroboros::spsc_inline<block, 2, ouroboros::atomic_concurrent,
                                         ouroboros::layout_policy<32, true>>;
struct alignas(32) guarded_block
{
    block before;
    block value;
    block after;
};
struct alignas(32) guarded_ring
{
    block before;
    ring_type ring;
    block after;
};
static guarded_block source, sink;
static guarded_ring storage;
std::uint32_t requests, transfers, cancellations, reclaims, blocked;
volatile std::uint32_t& reg(std::uintptr_t p)
{
    return *reinterpret_cast<volatile std::uint32_t*>(p);
}
void barrier()
{
    asm volatile("dsb; isb" ::: "memory");
}
void clean(void* p, std::size_t n, void*)
{
    barrier();
    for (auto a = reinterpret_cast<std::uintptr_t>(p); a < reinterpret_cast<std::uintptr_t>(p) + n;
         a += 32)
        reg(0xE000EF68) = a;
    barrier();
}
void invalidate(void* p, std::size_t n, void*)
{
    barrier();
    for (auto a = reinterpret_cast<std::uintptr_t>(p); a < reinterpret_cast<std::uintptr_t>(p) + n;
         a += 32)
        reg(0xE000EF5C) = a;
    barrier();
}
const ouroboros::cache_ops cache{clean, invalidate, nullptr, 32};
bool dma(const void* src, void* dst)
{
    const auto a = reinterpret_cast<std::uintptr_t>(src), b = reinterpret_cast<std::uintptr_t>(dst);
    if (a < 0x24000000 || a + 32 > 0x24080000 || b < 0x24000000 || b + 32 > 0x24080000 ||
        ((a | b) & 31))
        return false;
    reg(0x580244d8) = reg(0x580244d8) | 1U;
    barrier();
    if (reg(0x40020010) & 1U)
        return false;
    reg(0x40020008) = 0x3d;
    reg(0x40020024) = 7;
    reg(0x40020014) = 8;
    reg(0x40020018) = a;
    reg(0x4002001c) = b;
    barrier();
    reg(0x40020010) =
        (2U << 6) | (1U << 9) | (1U << 10) | (2U << 11) | (2U << 13) | (1U << 16) | 1U;
    for (unsigned spins = 0; spins < 2000000; ++spins)
    {
        const auto flags = reg(0x40020000);
        if (flags & 0x0d)
            break;
        if ((flags & 0x20) && !(reg(0x40020010) & 1U))
        {
            barrier();
            ++transfers;
            return true;
        }
    }
    // A failed/quiescing transfer is never completed to the library.
    reg(0x40020010) = reg(0x40020010) & ~1U;
    barrier();
    return false;
}
bool guard(const block& b)
{
    invalidate(const_cast<block*>(&b), 32, nullptr);
    for (auto v : b.bytes)
        if (v != 0xa5)
            return false;
    return true;
}
bool guards()
{
    return guard(source.before) && guard(source.after) && guard(sink.before) && guard(sink.after) &&
           guard(storage.before) && guard(storage.after);
}
} // namespace
extern "C" int aether_dma_init()
{
    memset(&source, 0xa5, sizeof(source));
    memset(&sink, 0xa5, sizeof(sink));
    memset(&storage.before, 0xa5, 32);
    memset(&storage.after, 0xa5, 32);
    clean(&source, sizeof(source), nullptr);
    clean(&sink, sizeof(sink), nullptr);
    clean(&storage, sizeof(storage), nullptr);
    if (((reg(0xE000ED14) >> 16) & 3) != 3)
        return -1;
    // Partial-line invalidation must fail before issuing the injected instruction.
    if (ouroboros::invalidate_for_device_write(
            ouroboros::element_span<std::uint8_t>{source.value.bytes + 1, 8}, cache) ==
        status::k_ok)
        return -2;
    printk("AETHER_DMA_READY source=%x ring=%x sink=%x cache=3 line=32\n", (unsigned)&source.value,
           (unsigned)storage.ring.data(), (unsigned)&sink.value);
    return 0;
}
extern "C" int aether_dma_copy(const std::uint8_t* input, std::uint8_t* output, std::uint32_t size)
{
    if (size > 8)
        return -1;
    auto& ring = storage.ring;
    ring_type::write_reservation cancelled;
    if (ring.reserve_write_contiguous(1, &cancelled) != status::k_ok ||
        cancelled.cancel() != status::k_ok)
        return -2;
    ++cancellations;
    ring_type::write_reservation w;
    if (ring.reserve_write_contiguous(1, &w) != status::k_ok || w.mark_external() != status::k_ok ||
        w.cancel() != status::k_device_owned)
        return -3;
    ++blocked;
    memset(source.value.bytes, 0, 32);
    memcpy(source.value.bytes, input, size);
    const auto span = w.spans();
    if (ouroboros::clean_for_device_read(ouroboros::element_span<block>{&source.value, 1}, cache) !=
            status::k_ok ||
        ouroboros::invalidate_region_for_device_write(span, cache) != status::k_ok ||
        !dma(&source.value, span.first.data) ||
        ouroboros::invalidate_region_for_device_write(span, cache) != status::k_ok ||
        w.complete_after_quiesce(1) != status::k_ok)
        return -4;
    ring_type::read_reservation r;
    if (ring.reserve_read_contiguous(1, &r) != status::k_ok || r.mark_external() != status::k_ok ||
        r.cancel() != status::k_device_owned)
        return -5;
    ++blocked;
    if (ouroboros::clean_region_for_device_read(r.spans(), cache) != status::k_ok ||
        ouroboros::invalidate_for_device_write(ouroboros::element_span<block>{&sink.value, 1},
                                               cache) != status::k_ok ||
        !dma(r.spans().first.data, &sink.value) ||
        ouroboros::invalidate_for_device_write(ouroboros::element_span<block>{&sink.value, 1},
                                               cache) != status::k_ok ||
        r.complete_after_quiesce(1) != status::k_ok)
        return -6;
    ++reclaims;
    if (memcmp(&sink.value, &source.value, 32) || !guards() || ring.readable_count() != 0 ||
        ring.writable_count() != 2)
        return -7;
    memcpy(output, sink.value.bytes, size);
    ++requests;
    return 0;
}
extern "C" void aether_dma_report()
{
    printk("AETHER_DMA requests=%u transfers=%u cancellations=%u reclaims=%u blocked=%u "
           "sentinels=%u free=%u\n",
           requests, transfers, cancellations, reclaims, blocked, guards() ? 1 : 0,
           storage.ring.writable_count());
}

#include <aeolus/platforms/hosted.hpp>
#include <aeolus/platforms/linux_epoll.hpp>
#include <ouroboros/spsc_queue.hpp>
#include <ouroboros/version.hpp>
static_assert(ouroboros::version::k_packed == 0x020000);
#include <sys/resource.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <time.h>
static bool auditing = false;
static unsigned long long audited_allocations = 0;
extern "C" void* __real_malloc(std::size_t);
extern "C" void* __real_calloc(std::size_t, std::size_t);
extern "C" void* __real_realloc(void*, std::size_t);
extern "C" void* __wrap_malloc(std::size_t n)
{
    if (auditing)
        ++audited_allocations;
    return __real_malloc(n);
}
extern "C" void* __wrap_calloc(std::size_t n, std::size_t size)
{
    if (auditing)
        ++audited_allocations;
    return __real_calloc(n, size);
}
extern "C" void* __wrap_realloc(void* p, std::size_t n)
{
    if (auditing)
        ++audited_allocations;
    return __real_realloc(p, n);
}
void* operator new(std::size_t n)
{
    void* p = __wrap_malloc(n);
    if (!p)
        std::abort();
    return p;
}
void* operator new[](std::size_t n)
{
    return ::operator new(n);
}
void operator delete(void* p) noexcept
{
    std::free(p);
}
void operator delete[](void* p) noexcept
{
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}
#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            std::fprintf(stderr, "CHECK failed %d: %s\n", __LINE__, #x);                           \
            std::abort();                                                                          \
        }                                                                                          \
    } while (false)
namespace
{
struct Packet
{
    std::uint8_t data[8];
    std::uint16_t size;
};
struct Pipeline
{
    ouroboros::spsc_inline<Packet, 1> ring;
    aeolus::executor executor;
    aeolus::hosted::mutex_sync sync;
    aeolus::linux_platform::epoll_reactor reactor;
    aeolus::static_storage<1, 0, 1> storage;
    aeolus::linux_platform::static_epoll_storage<1> watches;
    aeolus::source_id source{};
    Packet result{};
    std::uint64_t published{}, reclaimed{}, cancelled{}, full{}, dispatched{};
    Pipeline()
    {
        aeolus::executor_config config;
        config.max_sources = 1;
        config.max_work_items = 0;
        config.max_timers = 1;
        config.sync = sync.ops();
        config.clock = aeolus::linux_platform::monotonic_clock_ops();
        config.wait = reactor.ops();
        CHECK(executor.init(config, storage) == aeolus::status::ok);
        CHECK(reactor.init(executor, watches) == aeolus::status::ok);
        auto added = executor.register_source(deliver, this);
        CHECK(added.ok());
        source = added.value();
    }
    static void deliver(aeolus::source_id, aeolus::event_mask, void* raw) noexcept
    {
        auto& self = *static_cast<Pipeline*>(raw);
        decltype(ring)::read_reservation read;
        CHECK(self.ring.reserve_read(1, &read) == ouroboros::status::k_ok);
        self.result = read.spans().first.data[0];
        CHECK(read.release(1) == ouroboros::status::k_ok);
        ++self.reclaimed;
        ++self.dispatched;
    }
    void copy(const std::uint8_t* data, std::uint16_t size, std::uint8_t* output)
    {
        CHECK(size <= 8);
        auditing = true;
        decltype(ring)::write_reservation abandoned;
        CHECK(ring.reserve_write(1, &abandoned) == ouroboros::status::k_ok);
        CHECK(abandoned.cancel() == ouroboros::status::k_ok);
        ++cancelled;
        decltype(ring)::write_reservation write;
        CHECK(ring.reserve_write(1, &write) == ouroboros::status::k_ok);
        auto& packet = write.spans().first.data[0];
        packet.size = size;
        std::memcpy(packet.data, data, size);
        CHECK(write.commit(1) == ouroboros::status::k_ok);
        ++published;
        Packet rejected{};
        CHECK(ring.push(rejected) == ouroboros::status::k_full);
        ++full;
        CHECK(executor.notify(source) == aeolus::status::ok);
        auto run = executor.run_once(aeolus::execution_policy::bounded(1));
        CHECK(run.code == aeolus::status::ok || run.code == aeolus::status::budget_exhausted);
        CHECK(run.operations_executed == 1);
        CHECK(reclaimed == published && dispatched == published && ring.readable_count() == 0);
        CHECK(result.size == size);
        std::memcpy(output, result.data, size);
        auditing = false;
        CHECK(audited_allocations == 0);
        if (published % 4096 == 0)
            metrics();
    }
    void metrics()
    {
        rusage usage{};
        CHECK(getrusage(RUSAGE_SELF, &usage) == 0);
        timespec now{};
        CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
        std::fprintf(stderr,
                     "REMOTE_METRICS "
                     "{\"published\":%llu,\"reclaimed\":%llu,\"monotonic_ns\":%llu,\"user_us\":%"
                     "llu,\"system_us\":%llu,\"maxrss_kib\":%ld,\"audited_allocations\":%llu,"
                     "\"pipeline_bytes\":%zu}\n",
                     (unsigned long long)published, (unsigned long long)reclaimed,
                     (unsigned long long)now.tv_sec * 1000000000ULL +
                         (unsigned long long)now.tv_nsec,
                     (unsigned long long)usage.ru_utime.tv_sec * 1000000ULL +
                         (unsigned long long)usage.ru_utime.tv_usec,
                     (unsigned long long)usage.ru_stime.tv_sec * 1000000ULL +
                         (unsigned long long)usage.ru_stime.tv_usec,
                     usage.ru_maxrss, audited_allocations, sizeof(*this));
        std::fflush(stderr);
    }
    void finish()
    {
        metrics();
        CHECK(published == reclaimed && published == dispatched && published == cancelled &&
              published == full);
        CHECK(executor.unregister_source(source) == aeolus::status::ok);
        CHECK(reactor.deinit() == aeolus::status::ok);
        CHECK(executor.deinit() == aeolus::status::ok);
        std::fprintf(stderr,
                     "pipeline_published=%llu reclaimed=%llu reservation_cancelled=%llu full=%llu "
                     "dispatched=%llu\n",
                     (unsigned long long)published, (unsigned long long)reclaimed,
                     (unsigned long long)cancelled, (unsigned long long)full,
                     (unsigned long long)dispatched);
    }
};
Pipeline& pipeline()
{
    static Pipeline value;
    return value;
}
} // namespace
extern "C" void pipeline_copy(const std::uint8_t* data, std::uint16_t size, std::uint8_t* output)
{
    pipeline().copy(data, size, output);
}
extern "C" void pipeline_finish()
{
    pipeline().finish();
}

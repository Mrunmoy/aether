// SPDX-License-Identifier: MIT
// Linux installed-package integration fixture; not a production transport adapter.
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <aeolus/platforms/hosted.hpp>
#include <aeolus/platforms/linux_epoll.hpp>
#include <aether/core/pubsub.hpp>
#include <aether/core/rpc.hpp>
#include <aether/transports/shared_publication.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <new>
#include <optional>
#include <signal.h>
#include <spsc/RingBuffer.h>
using namespace aether::core;
using namespace aether::transports;
namespace
{
constexpr std::size_t processes = 6, subscribers = 4, blocks = 240, slots = 128, bytes = 4096;
constexpr std::uint64_t interval = 25000000, watchdog = 12000000000ULL;
constexpr std::uint32_t topic = 901, generation = 81;
void check(bool v, int line)
{
    if (!v)
    {
        std::fprintf(stderr, "FAIL line=%d pid=%d errno=%d\n", line, ::getpid(), errno);
        std::exit(1);
    }
}
#define CHECK(x) check((x), __LINE__)
void untraced()
{
    FILE* file = std::fopen("/proc/self/status", "r");
    CHECK(file != nullptr);
    char line[256]{};
    bool found = false;
    while (std::fgets(line, sizeof(line), file))
        if (std::strncmp(line, "TracerPid:", 10) == 0)
        {
            CHECK(std::strtoul(line + 10, nullptr, 10) == 0);
            found = true;
        }
    CHECK(std::fclose(file) == 0 && found);
}
std::uint64_t now()
{
    auto c = aeolus::linux_platform::monotonic_clock_ops();
    return c.now_ns(c.context);
}
unsigned threads()
{
    DIR* d = ::opendir("/proc/self/task");
    CHECK(d);
    unsigned n = 0;
    while (auto* e = ::readdir(d))
        if (e->d_name[0] != '.')
            ++n;
    CHECK(::closedir(d) == 0);
    return n;
}
struct acquisition
{
    std::uint32_t sequence{}, slot{};
};
static_assert(sizeof(acquisition) == 8);
struct acknowledgment
{
    lease_handle lease{};
    std::uint32_t sequence{};
};
static_assert(sizeof(acknowledgment) <= 64);
// Copy fixed local POD into a public bounded shared_channel. No raw pointers cross processes.
template <class T>
std::span<const std::uint8_t> encoded(const T& v)
{
    return {reinterpret_cast<const std::uint8_t*>(&v), sizeof(v)};
}
template <class T>
T decoded(std::span<const std::uint8_t> data)
{
    CHECK(data.size() == sizeof(T));
    T v{};
    std::memcpy(&v, data.data(), sizeof(v));
    return v;
}
struct alignas(64) region
{
    std::array<std::byte, 16384> storage{};
};
struct shared_state
{
    ouroboros::spsc::RingBuffer<acquisition, 4> acquisition_ring;
    region acquisition_lane, requests, responses;
    std::array<region, subscribers> delivery, ack;
    std::array<std::array<std::uint8_t, bytes>, slots> payload{};
    std::array<std::atomic<bool>, slots> free;
    std::atomic<bool> acquisition_done{false}, acquisition_waiting{false};
    std::array<std::atomic<bool>, subscribers> ack_waiting{};
    std::array<std::atomic<std::uint32_t>, subscribers> accepted{}, rejected{};
    std::uint64_t start{};
};
struct runner
{
    shared_state& s;
    std::array<int, processes> events;
    unsigned role;
    bool use_aeolus, use_ouro;
    shared_channel ingress, requests, responses;
    std::array<pending_request, 4> rpc_entries{};
    std::optional<rpc_tracker> rpc;
    std::array<request_key, 4> rpc_keys{};
    std::array<std::uint32_t, 4> rpc_sequence{};
    std::array<bool, 4> rpc_live{};
    request_key rpc_retained_key{};
    std::uint32_t rpc_retained_value{}, rpc_submitted{}, rpc_collected{}, rpc_executed{},
        rpc_sent{}, rpc_response_full{};
    std::uint64_t rpc_frame_bytes{};
    bool rpc_retained{}, rpc_request_closed{}, rpc_response_closed{};
    std::array<shared_channel, subscribers> output, ack;
    std::array<resource_entry, slots> resources{};
    std::array<lease_entry, slots * subscribers> leases{};
    std::array<unsigned, slots> resource_slots{};
    std::array<bool, slots> resource_live{};
    std::array<subscription_entry, subscribers> subscriptions{};
    ownership_ledger ledger;
    publisher pub;
    std::array<subscription_handle, subscribers> handles{};
    std::array<bool, subscribers> ack_closed{};
    std::array<std::uint32_t, subscribers> last_sequence{}, received_per{};
    std::array<std::array<bool, blocks>, subscribers> outstanding{};
    bool done{}, ingress_closed{}, outputs_closed{}, held{}, continue_pending{};
    acknowledgment retained{};
    std::uint32_t produced{}, consumed{}, released{}, reclaims{}, send_full{}, ack_full{},
        acquisition_full{};
    std::uint32_t source_callbacks{}, timer_callbacks{}, timer_arms{}, timer_cancels{}, cycles{},
        progress_count{}, wake_reads{}, wake_writes{}, max_dispatch{};
    std::uint64_t descriptor_bytes{}, ack_bytes{}, ingress_bytes{}, validated_bytes{},
        deadline_armed{}, stall_end{};
    std::array<bool, processes> wake_pending{};
    aeolus::executor executor;
    aeolus::hosted::mutex_sync sync;
    aeolus::linux_platform::epoll_reactor reactor;
    aeolus::static_storage<4, 0, 1> storage;
    aeolus::linux_platform::static_epoll_storage<1> watches;
    aeolus::source_id continuation{};
    aeolus::timer_id timer{};
    aeolus::linux_platform::fd_watch_id fdwatch{};
    rusage before{};
    static ownership_status authorize(void* raw, std::uint64_t caller, std::uint64_t owner,
                                      std::uint64_t borrower, buffer_descriptor d,
                                      ownership_operation op) noexcept
    {
        auto& r = *static_cast<runner*>(raw);
        if (owner != 1 || d.index >= slots)
            return ownership_status::permission_denied;
        if (op == ownership_operation::register_resource)
            return caller == 1 ? ownership_status::ok : ownership_status::permission_denied;
        if (op == ownership_operation::borrow)
            return caller == 1 && borrower >= 2 && borrower < processes &&
                           r.resource_live[d.index] &&
                           d.offset == r.resource_slots[d.index] * bytes && d.length == bytes
                       ? ownership_status::ok
                       : ownership_status::permission_denied;
        if (op == ownership_operation::release_producer)
            return caller == 1 ? ownership_status::ok : ownership_status::permission_denied;
        if (op == ownership_operation::release_lease)
            return caller == borrower && borrower >= 2 && borrower < processes
                       ? ownership_status::ok
                       : ownership_status::permission_denied;
        return ownership_status::permission_denied;
    }
    static ownership_status reclaim(void* raw, buffer_descriptor d) noexcept
    {
        auto& r = *static_cast<runner*>(raw);
        CHECK(d.index < slots && r.resource_live[d.index]);
        const auto slot = r.resource_slots[d.index];
        CHECK(!r.s.free[slot].load(std::memory_order_acquire));
        r.resource_live[d.index] = false;
        r.s.free[slot].store(true, std::memory_order_release);
        ++r.reclaims;
        return ownership_status::ok;
    }
    runner(shared_state& state, std::array<int, processes> f, unsigned id, bool aeolus_mode,
           bool ouro_mode)
        : s(state)
        , events(f)
        , role(id)
        , use_aeolus(aeolus_mode)
        , use_ouro(ouro_mode)
        , ledger(resources, leases, {this, authorize, reclaim})
        , pub(ledger, subscriptions)
    {
        CHECK(ingress.attach(s.acquisition_lane.storage, generation) == shared_status::ok);
        CHECK(requests.attach(s.requests.storage, generation) == shared_status::ok);
        CHECK(responses.attach(s.responses.storage, generation) == shared_status::ok);
        if (role == 1)
            rpc.emplace(as_sender(requests), rpc_entries);
        for (unsigned i = 0; i < subscribers; ++i)
        {
            CHECK(output[i].attach(s.delivery[i].storage, generation) == shared_status::ok);
            CHECK(ack[i].attach(s.ack[i].storage, generation) == shared_status::ok);
        }
        if (role == 0)
            for (unsigned i = 0; i < subscribers; ++i)
            {
                auto v = pub.subscribe(topic, i + 2, as_publication_queue(output[i]));
                CHECK(v.status == publication_status::ok);
                handles[i] = v.subscription;
            }
        // Storage's first 2.5 seconds model a disk stall; queues remain bounded.
        if (role == 3)
            stall_end = s.start + 100 * interval;
    }
    static void source(aeolus::source_id, aeolus::event_mask, void* raw) noexcept
    {
        auto& r = *static_cast<runner*>(raw);
        ++r.source_callbacks;
        r.continue_pending = false;
        r.progress();
    }
    static void tick(const aeolus::timer_event& e, void* raw) noexcept
    {
        auto& r = *static_cast<runner*>(raw);
        CHECK(e.id == r.timer);
        r.timer = {};
        r.deadline_armed = 0;
        ++r.timer_callbacks;
        r.progress();
    }
    void resume()
    {
        continue_pending = true;
        if (use_aeolus)
            CHECK(executor.notify(continuation) == aeolus::status::ok);
    }
    std::uint64_t deadline() const
    {
        auto d = s.start + watchdog;
        if (role == 1 && produced < blocks)
        {
            const bool space = use_ouro ? s.acquisition_ring.writeAvailable() != 0
                                        : ingress.pending().count < ingress.capacity();
            if (space)
                d = std::min(d, s.start + produced * interval);
        }
        if (role == 1 && rpc_collected < 16)
            d = std::min<std::uint64_t>(d, s.start + 2000000000ULL);
        if (stall_end)
            d = std::min(d, stall_end);
        return d;
    }
    void arm()
    {
        if (!use_aeolus || done)
            return;
        auto d = deadline();
        if (timer.valid() && d == deadline_armed)
            return;
        if (timer.valid())
        {
            CHECK(executor.cancel_timer(timer) == aeolus::status::ok);
            ++timer_cancels;
        }
        auto t = executor.register_timer(d, 0, aeolus::timer_policy::one_shot, tick, this);
        CHECK(t.ok());
        timer = t.value();
        deadline_armed = d;
        ++timer_arms;
    }
    void notify(unsigned who)
    {
        CHECK(who < processes);
        wake_pending[who] = true;
    }
    void flush()
    {
        for (unsigned i = 0; i < processes; ++i)
            if (wake_pending[i])
            {
                std::uint64_t one = 1;
                CHECK(::write(events[i], &one, sizeof(one)) == sizeof(one));
                ++wake_writes;
                wake_pending[i] = false;
            }
    }
    void drain_wake()
    {
        std::uint64_t credit{};
        const auto r = ::read(events[role], &credit, sizeof(credit));
        ++wake_reads;
        CHECK(r == sizeof(credit) || (r < 0 && errno == EAGAIN));
    }
    void acquisition_work(std::uint64_t time)
    {
        if (produced == blocks)
        {
            done = rpc_collected == 16 && rpc_response_closed;
            return;
        }
        if (time < s.start + produced * interval)
            return;
        const auto slot = produced % slots;
        CHECK(s.free[slot].load(
            std::memory_order_acquire)); // Bound must cover this workload's outstanding consumers.
        // Queue-space check before writing avoids rebuilding/overwriting a retained acquisition.
        if (use_ouro)
        {
            if (s.acquisition_ring.writeAvailable() == 0)
            {
                ++acquisition_full;
                s.acquisition_waiting.store(true, std::memory_order_seq_cst);
                if (s.acquisition_ring.writeAvailable() != 0)
                    resume();
                return;
            }
        }
        else
        {
            auto p = ingress.pending();
            CHECK(p.status == shared_status::ok);
            if (p.count == ingress.capacity())
            {
                ++acquisition_full;
                s.acquisition_waiting.store(true, std::memory_order_seq_cst);
                if (ingress.pending().count < ingress.capacity())
                    resume();
                return;
            }
        }
        s.free[slot].store(false, std::memory_order_release);
        for (std::size_t j = 0; j < bytes; ++j)
            s.payload[slot][j] = static_cast<std::uint8_t>((produced + j) & 255U);
        acquisition item{produced, static_cast<std::uint32_t>(slot)};
        if (use_ouro)
            CHECK(s.acquisition_ring.push(item));
        else
            CHECK(ingress.send(topic, encoded(item)) == shared_status::ok);
        ingress_bytes += sizeof(item);
        ++produced;
        notify(0);
        if (produced == blocks)
        {
            s.acquisition_done.store(true, std::memory_order_release);
            if (!use_ouro)
                CHECK(ingress.shutdown() == shared_status::ok);
            done = rpc_collected == 16 && rpc_response_closed;
        }
        else if (time >= s.start + produced * interval)
            resume();
    }
    void release_acks()
    {
        for (unsigned i = 0; i < subscribers; ++i)
        {
            unsigned n = 0;
            for (; n < 4; ++n)
            {
                std::array<std::uint8_t, 64> frame{};
                auto m = ack[i].receive(frame);
                if (m.status == shared_status::empty)
                    break;
                if (m.status == shared_status::closed)
                {
                    ack_closed[i] = true;
                    break;
                }
                CHECK(m.status == shared_status::ok && m.contract_id == topic);
                auto value = decoded<acknowledgment>({frame.data(), m.size});
                CHECK(value.sequence < blocks && outstanding[i][value.sequence]);
                outstanding[i][value.sequence] = false;
                CHECK(ledger.release_lease(i + 2, value.lease) == ownership_status::ok);
                ++released;
                ack_bytes += m.size;
                if (s.ack_waiting[i].exchange(false, std::memory_order_seq_cst))
                    notify(i + 2);
            }
            if (n == 4)
                resume();
        }
    }
    void publisher_work()
    {
        release_acks();
        unsigned n = 0;
        for (; n < 4 && !ingress_closed; ++n)
        {
            acquisition item{};
            bool got = false;
            if (use_ouro)
            {
                got = s.acquisition_ring.pop(item);
                if (!got && s.acquisition_done.load(std::memory_order_acquire))
                {
                    got = s.acquisition_ring.pop(item);
                    if (!got)
                        ingress_closed = true;
                }
            }
            else
            {
                std::array<std::uint8_t, 64> frame{};
                auto m = ingress.receive(frame);
                if (m.status == shared_status::ok)
                {
                    CHECK(m.contract_id == topic);
                    item = decoded<acquisition>({frame.data(), m.size});
                    got = true;
                }
                else
                    CHECK(m.status == shared_status::empty || m.status == shared_status::closed);
                ingress_closed = m.status == shared_status::closed;
            }
            if (!got)
                break;
            CHECK(item.sequence == consumed && item.slot == item.sequence % slots);
            ++consumed;
            ingress_bytes += sizeof(item);
            if (s.acquisition_waiting.exchange(false, std::memory_order_seq_cst))
                notify(1);
            auto registered = ledger.register_resource(1, 1, slots * bytes);
            CHECK(registered.status == ownership_status::ok);
            auto full = registered.descriptor;
            resource_slots[full.index] = item.slot;
            resource_live[full.index] = true;
            auto slice = full;
            slice.offset = item.slot * bytes;
            slice.length = bytes;
            std::array<subscriber_delivery, subscribers> results{};
            auto p = pub.publish(1, topic, slice, results);
            CHECK(p.status == publication_status::ok && p.matched == subscribers &&
                  p.delivered + p.rejected == subscribers);
            for (unsigned i = 0; i < subscribers; ++i)
            {
                if (results[i].status == publication_status::ok)
                {
                    s.accepted[i].fetch_add(1, std::memory_order_relaxed);
                    outstanding[i][item.sequence] = true;
                    descriptor_bytes += k_publication_descriptor_size;
                    notify(i + 2);
                }
                else
                {
                    CHECK(i == 1 && results[i].queue_status == error::full);
                    s.rejected[i].fetch_add(1, std::memory_order_relaxed);
                    ++send_full;
                }
            }
            CHECK(ledger.release_producer(1, full) == ownership_status::ok);
        }
        if (n == 4)
            resume();
        if (ingress_closed && !outputs_closed)
        {
            CHECK(consumed == blocks);
            pub.shutdown();
            for (unsigned i = 0; i < subscribers; ++i)
            {
                CHECK(output[i].shutdown() == shared_status::ok);
                notify(i + 2);
            }
            outputs_closed = true;
        }
        if (outputs_closed &&
            std::all_of(ack_closed.begin(), ack_closed.end(), [](bool v) { return v; }))
        {
            auto c = ledger.counts();
            CHECK(rpc_executed == 16 && rpc_sent == 16 && rpc_response_full > 0 &&
                  rpc_request_closed && rpc_response_closed);
            CHECK(c.resources == 0 && c.producers == 0 && c.leases == 0 &&
                  c.pending_reclaims == 0 && reclaims == blocks);
            for (auto h : handles)
            {
                auto r = pub.unsubscribe(1, h);
                CHECK(r.removed);
            }
            done = true;
        }
    }
    bool flush_ack(unsigned i)
    {
        if (!held)
            return true;
        auto e = ack[i].send(topic, encoded(retained));
        if (e == shared_status::full)
        {
            ++ack_full;
            s.ack_waiting[i].store(true, std::memory_order_seq_cst);
            // Recheck after publishing the waiter; a capacity release racing this
            // registration either sees the flag or is observed by this snapshot.
            if (ack[i].pending().count < ack[i].capacity())
                resume();
            return false;
        }
        CHECK(e == shared_status::ok);
        held = false;
        ack_bytes += sizeof(retained);
        notify(0);
        return true;
    }
    void consumer_work(std::uint64_t time)
    {
        if (stall_end)
        {
            if (time < stall_end)
                return;
            stall_end = 0;
        }
        const unsigned i = role - 2;
        unsigned n = 0;
        for (; n < 2; ++n)
        {
            if (!flush_ack(i))
                break;
            std::array<std::uint8_t, 64> frame{};
            auto m = output[i].receive(frame);
            if (m.status == shared_status::empty)
                break;
            if (m.status == shared_status::closed)
            {
                CHECK(ack[i].shutdown() == shared_status::ok);
                notify(0);
                done = true;
                break;
            }
            CHECK(m.status == shared_status::ok && m.contract_id == topic);
            auto p = decode_publication({frame.data(), m.size});
            CHECK(p.status == publication_status::ok && p.descriptor.length == bytes &&
                  p.descriptor.offset % bytes == 0 && p.descriptor.offset + bytes <= slots * bytes);
            const auto slot = static_cast<unsigned>(p.descriptor.offset / bytes);
            const auto sequence = s.payload[slot][0];
            // This finite run has fewer than 256 blocks; byte zero is the full sequence.
            CHECK(sequence < blocks && (!received_per[i] || sequence > last_sequence[i]));
            last_sequence[i] = sequence;
            ++received_per[i];
            for (std::size_t j = 0; j < bytes; ++j)
                CHECK(s.payload[slot][j] == static_cast<std::uint8_t>((sequence + j) & 255U));
            validated_bytes += bytes;
            descriptor_bytes += m.size;
            ++consumed;
            notify(0);
            retained = {p.lease, sequence};
            held = true; // All payload access ended before release acknowledgment.
        }
        (void)flush_ack(i);
        if (n == 2)
            resume();
    }
    bool flush_rpc_response()
    {
        if (!rpc_retained)
            return true;
        const auto e = send_response(as_sender(responses), generation, 902, rpc_retained_key, 0,
                                     encoded(rpc_retained_value));
        if (e == error::full)
        {
            ++rpc_response_full;
            return false;
        }
        CHECK(e == error::ok);
        rpc_retained = false;
        ++rpc_sent;
        rpc_frame_bytes += 24;
        notify(1);
        return true;
    }
    void rpc_server()
    {
        unsigned n = 0;
        for (; n < 2; ++n)
        {
            if (!flush_rpc_response())
                break;
            std::array<std::uint8_t, 64> frame{};
            auto m = requests.receive(frame);
            if (m.status == shared_status::empty)
                break;
            if (m.status == shared_status::closed)
            {
                rpc_request_closed = true;
                break;
            }
            CHECK(m.status == shared_status::ok && m.contract_id == 902);
            auto request = decode_request({frame.data(), m.size});
            CHECK(request.status == rpc_status::ok);
            const auto sequence = decoded<std::uint32_t>(request.payload);
            CHECK(sequence == rpc_executed && sequence < 16);
            ++rpc_executed;
            rpc_frame_bytes += m.size;
            rpc_retained_key = request.key;
            rpc_retained_value = sequence * 2 + 1;
            rpc_retained = true;
            notify(1);
        }
        if (n == 2)
            resume();
        if (flush_rpc_response() && rpc_sent == 16 && !rpc_response_closed)
        {
            CHECK(responses.shutdown() == shared_status::ok);
            rpc_response_closed = true;
            notify(1);
        }
    }
    void rpc_client(std::uint64_t time)
    {
        CHECK(rpc->expire(time) == rpc_status::ok);
        // Hold response reads until the acquisition start deadline, exercising
        // the independent server's capacity-one output and retained-result retry.
        if (time >= s.start)
        {
            unsigned n = 0;
            for (; n < 2; ++n)
            {
                std::array<std::uint8_t, 64> frame{};
                auto m = responses.receive(frame);
                if (m.status == shared_status::empty)
                    break;
                if (m.status == shared_status::closed)
                {
                    rpc_response_closed = true;
                    break;
                }
                CHECK(m.status == shared_status::ok && m.contract_id == 902);
                CHECK(rpc->accept_response(902, {frame.data(), m.size}) == rpc_status::ok);
                rpc_frame_bytes += m.size;
                notify(0);
            }
            if (n == 2)
                resume();
        }
        for (unsigned i = 0; i < 4; ++i)
        {
            if (rpc_live[i])
            {
                auto p = rpc->poll(rpc_keys[i]);
                if (p.status == rpc_status::pending)
                    continue;
                std::uint32_t value{};
                auto result = rpc->take(rpc_keys[i],
                                        {reinterpret_cast<std::uint8_t*>(&value), sizeof(value)});
                CHECK(result.status == rpc_status::ok && result.state == rpc_state::responded &&
                      result.remote_status == 0 && value == rpc_sequence[i] * 2 + 1);
                rpc_live[i] = false;
                ++rpc_collected;
            }
            if (rpc_submitted < 16)
            {
                auto result =
                    rpc->submit(902, encoded(rpc_submitted), {true, s.start + 2000000000ULL});
                if (result.status == rpc_status::transport_rejected)
                {
                    CHECK(result.transport_status == error::full);
                    break;
                }
                CHECK(result.status == rpc_status::ok);
                rpc_keys[i] = result.key;
                rpc_sequence[i] = rpc_submitted++;
                rpc_live[i] = true;
                rpc_frame_bytes += 20;
                notify(0);
            }
        }
        if (rpc_submitted == 16 && !rpc_request_closed)
        {
            CHECK(requests.shutdown() == shared_status::ok);
            rpc_request_closed = true;
            notify(0);
        }
    }
    void progress()
    {
        if (done)
            return;
        CHECK(threads() == 1);
        ++progress_count;
        auto t = now();
        CHECK(t < s.start + watchdog);
        drain_wake();
        if (role == 0)
        {
            rpc_server();
            publisher_work();
        }
        else if (role == 1)
        {
            rpc_client(t);
            acquisition_work(t);
        }
        else
            consumer_work(t);
        flush();
        arm();
    }
    void run()
    {
        untraced();
        CHECK(::getrusage(RUSAGE_SELF, &before) == 0);
        if (use_aeolus)
        {
            aeolus::executor_config c;
            c.max_sources = 4;
            c.max_work_items = 0;
            c.max_timers = 1;
            c.sync = sync.ops();
            c.clock = aeolus::linux_platform::monotonic_clock_ops();
            c.wait = reactor.ops();
            CHECK(executor.init(c, storage) == aeolus::status::ok);
            CHECK(reactor.init(executor, watches) == aeolus::status::ok);
            auto src = executor.register_source(source, this);
            CHECK(src.ok());
            continuation = src.value();
            auto w = reactor.watch_fd(events[role], aeolus::events::k_readable, source, this);
            CHECK(w.ok());
            fdwatch = w.value();
        }
        progress();
        while (!done)
        {
            ++cycles;
            if (use_aeolus)
            {
                CHECK(reactor.poll_ready_fds() == aeolus::status::ok);
                auto r = executor.run_once(aeolus::execution_policy::bounded(4));
                CHECK(r.code == aeolus::status::ok || r.code == aeolus::status::budget_exhausted);
                CHECK(r.operations_executed <= 4);
                max_dispatch = std::max(max_dispatch, r.operations_executed);
            }
            else
            {
                const auto t = now(), d = deadline();
                const int timeout =
                    continue_pending || t >= d ? 0 : static_cast<int>((d - t + 999999) / 1000000);
                pollfd f{events[role], POLLIN, 0};
                CHECK(::poll(&f, 1, timeout) >= 0);
                if (now() >= d)
                    ++timer_callbacks;
                else
                    ++source_callbacks;
                continue_pending = false;
                progress();
            }
        }
        if (use_aeolus)
        {
            if (timer.valid())
                CHECK(executor.cancel_timer(timer) == aeolus::status::ok);
            CHECK(reactor.unwatch_fd(fdwatch) == aeolus::status::ok);
            CHECK(executor.unregister_source(continuation) == aeolus::status::ok);
            CHECK(executor.stats().accepted_work == 0);
            CHECK(reactor.deinit() == aeolus::status::ok);
            CHECK(executor.deinit() == aeolus::status::ok);
        }
        if (role >= 2)
            CHECK(consumed == s.accepted[role - 2].load());
        rusage after{};
        CHECK(::getrusage(RUSAGE_SELF, &after) == 0);
        std::printf(
            "{\"kind\":\"daq\",\"aeolus\":%s,\"ouroboros\":%s,\"role\":%u,\"pid\":%d,\"threads\":1,"
            "\"produced\":%u,\"consumed\":%u,\"released\":%u,\"reclaims\":%u,\"delivery_full\":%u,"
            "\"ack_full\":%u,\"acquisition_full\":%u,\"timer_callbacks\":%u,\"source_callbacks\":%"
            "u,\"progress\":%u,\"wait_cycles\":%u,\"wake_write_attempts\":%u,\"wake_read_"
            "attempts\":%u,\"descriptor_bytes\":%llu,\"ack_bytes\":%llu,\"acquisition_bytes\":%llu,"
            "\"validated_bytes\":%llu,\"shared_mapping_bytes\":%zu,\"ouroboros_queue_bytes\":%zu,"
            "\"rpc_submitted\":%u,\"rpc_collected\":%u,\"rpc_executed\":%u,\"rpc_sent\":%u,\"rpc_"
            "response_full\":%u,\"rpc_frame_bytes\":%llu,\"resources_final\":%zu,\"leases_final\":%"
            "zu,\"max_dispatch\":%u,\"timer_arms\":%u,"
            "\"timer_cancels\":%u,\"cpu_user_us\":%lld,\"cpu_system_us\":%lld,\"voluntary_"
            "switches\":%ld,\"involuntary_switches\":%ld,\"maxrss_kib\":%ld}\n",
            use_aeolus ? "true" : "false", use_ouro ? "true" : "false", role, ::getpid(), produced,
            consumed, released, reclaims, send_full, ack_full, acquisition_full, timer_callbacks,
            source_callbacks, progress_count, cycles, wake_writes, wake_reads,
            static_cast<unsigned long long>(descriptor_bytes),
            static_cast<unsigned long long>(ack_bytes),
            static_cast<unsigned long long>(ingress_bytes),
            static_cast<unsigned long long>(validated_bytes), sizeof(s), sizeof(s.acquisition_ring),
            rpc_submitted, rpc_collected, rpc_executed, rpc_sent, rpc_response_full,
            static_cast<unsigned long long>(rpc_frame_bytes), ledger.counts().resources,
            ledger.counts().leases, max_dispatch, timer_arms, timer_cancels,
            static_cast<long long>((after.ru_utime.tv_sec - before.ru_utime.tv_sec) * 1000000 +
                                   after.ru_utime.tv_usec - before.ru_utime.tv_usec),
            static_cast<long long>((after.ru_stime.tv_sec - before.ru_stime.tv_sec) * 1000000 +
                                   after.ru_stime.tv_usec - before.ru_stime.tv_usec),
            after.ru_nvcsw - before.ru_nvcsw, after.ru_nivcsw - before.ru_nivcsw, after.ru_maxrss);
        std::fflush(stdout);
    }
};
} // namespace
int main(int argc, char** argv)
{
    CHECK(argc == 3);
    bool aeolus_mode = std::strcmp(argv[1], "aeolus") == 0,
         ouro_mode = std::strcmp(argv[2], "ouroboros") == 0;
    CHECK(aeolus_mode || std::strcmp(argv[1], "native") == 0);
    CHECK(ouro_mode || std::strcmp(argv[2], "aether") == 0);
    CHECK(std::atomic<std::uint32_t>::is_always_lock_free &&
          std::atomic<bool>::is_always_lock_free);
    ::alarm(15);
    CHECK(::setpriority(PRIO_PROCESS, 0, 10) == 0);
    CHECK(threads() == 1);
    void* memory = ::mmap(nullptr, sizeof(shared_state), PROT_READ | PROT_WRITE,
                          MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    CHECK(memory != MAP_FAILED);
    auto* s = new (memory) shared_state;
    for (auto& f : s->free)
    {
        f.store(true);
    }
    CHECK(initialize_shared_region(s->requests.storage, 4, generation) == shared_status::ok);
    CHECK(initialize_shared_region(s->responses.storage, 1, generation) == shared_status::ok);
    CHECK(initialize_shared_region(s->acquisition_lane.storage, 4, generation) ==
          shared_status::ok);
    for (unsigned i = 0; i < subscribers; ++i)
    {
        CHECK(initialize_shared_region(s->delivery[i].storage, i == 1 ? 64 : 4, generation) ==
              shared_status::ok);
        CHECK(initialize_shared_region(s->ack[i].storage, 64, generation) == shared_status::ok);
    }
    std::array<int, processes> events{};
    for (auto& fd : events)
    {
        fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        CHECK(fd >= 0);
    }
    s->start = now() + 100000000;
    std::array<pid_t, processes - 1> children{};
    for (unsigned role = 1; role < processes; ++role)
    {
        auto pid = ::fork();
        CHECK(pid >= 0);
        if (pid == 0)
        {
            runner r(*s, events, role, aeolus_mode, ouro_mode);
            r.run();
            for (auto fd : events)
                CHECK(::close(fd) == 0);
            CHECK(::munmap(memory, sizeof(shared_state)) == 0);
            return 0;
        }
        children[role - 1] = pid;
    }
    {
        runner r(*s, events, 0, aeolus_mode, ouro_mode);
        r.run();
    }
    for (auto pid : children)
    {
        int status{};
        CHECK(::waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    for (unsigned i = 0; i < subscribers; ++i)
    {
        auto a = s->accepted[i].load(), r = s->rejected[i].load();
        CHECK(a + r == blocks);
        if (i == 1)
            CHECK(r > 0);
        else
            CHECK(a == blocks && r == 0);
        std::printf("{\"kind\":\"subscriber\",\"index\":%u,\"accepted\":%u,\"rejected\":%u}\n", i,
                    a, r);
    }
    for (auto& f : s->free)
        CHECK(f.load());
    for (auto fd : events)
        CHECK(::close(fd) == 0);
    s->~shared_state();
    CHECK(::munmap(memory, sizeof(shared_state)) == 0);
    return 0;
}

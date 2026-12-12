// SPDX-License-Identifier: MIT
#include <poll.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <aeolus/platforms/hosted.hpp>
#include <aeolus/platforms/linux_epoll.hpp>
#include <aether/core/rpc.hpp>
#include <aether/transports/linux_ipc.hpp>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <optional>
#include <signal.h>

namespace
{
using namespace aether::core;
using namespace aether::transports;
constexpr std::uint32_t k_total = 128;
constexpr std::uint32_t k_contract = 7101;
constexpr std::uint32_t k_capacity = 4;
constexpr std::size_t k_window = 8;
constexpr std::uint64_t k_idle = 25000000;
constexpr std::uint64_t k_watchdog = 10000000000ULL;
void check(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "FAIL line=%d pid=%d errno=%d\n", line, ::getpid(), errno);
        std::exit(1);
    }
}
#define CHECK(value) check((value), __LINE__)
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
    const auto clock = aeolus::linux_platform::monotonic_clock_ops();
    return clock.now_ns(clock.context);
}
std::size_t entries(const char* name)
{
    DIR* directory = ::opendir(name);
    CHECK(directory != nullptr);
    std::size_t count = 0;
    while (const auto* item = ::readdir(directory))
        if (item->d_name[0] != '.')
            ++count;
    CHECK(::closedir(directory) == 0);
    return count;
}
void put(std::array<std::uint8_t, 32>& data, std::uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        data[i] = static_cast<std::uint8_t>(value >> (8U * i));
    for (std::size_t i = 4; i < data.size(); ++i)
        data[i] = static_cast<std::uint8_t>((value + i) & 255U);
}
std::uint32_t get(std::span<const std::uint8_t> data)
{
    CHECK(data.size() == 32);
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= static_cast<std::uint32_t>(data[i]) << (8U * i);
    std::array<std::uint8_t, 32> expected{};
    put(expected, value);
    CHECK(std::memcmp(data.data(), expected.data(), expected.size()) == 0);
    return value;
}
struct ticket
{
    request_key key{};
    std::uint32_t sequence{};
    bool live{};
    std::uint64_t deadline{};
};
struct watch
{
    aeolus::linux_platform::fd_watch_id id{};
    int fd{-1};
    aeolus::event_mask interest{};
};
struct session
{
    bool integrated{};
    bool server{};
    bool done{};
    bool initialized_rpc{};
    bool shutdown_sent{};
    bool incoming_closed{};
    bool retained{};
    bool continuation_pending{};
    bool first_peer_wake{};
    bool initial_client_batch{true};
    bool notification_pending{};
    bool server_resumed{};
    ipc_listener listener;
    ipc_connection connection;
    std::array<pending_request, k_window> pending{};
    std::optional<rpc_tracker> rpc;
    std::array<ticket, k_window> tickets{};
    std::array<request_key, k_total / 16> cancelled_keys{};
    std::array<std::uint8_t, 32> retained_result{};
    request_key retained_key{};
    aeolus::executor executor;
    aeolus::hosted::mutex_sync synchronization;
    aeolus::linux_platform::epoll_reactor reactor;
    aeolus::static_storage<8, 0, 2> storage;
    aeolus::linux_platform::static_epoll_storage<3> watches;
    aeolus::source_id continuation{};
    aeolus::timer_id timer{};
    std::array<watch, 3> descriptors{};
    std::uint64_t start{now()};
    std::uint64_t armed_deadline{};
    std::uint64_t idle_deadline{};
    std::uint32_t timer_arms{}, timer_cancels{}, progress_calls{}, idle_timer_start{},
        idle_source_start{};
    std::uint32_t idle_timer_callbacks{}, idle_source_callbacks{}, idle_loop_start{},
        idle_wait_cycles{};
    std::uint32_t max_wakes_per_progress{};
    std::uint64_t idle_elapsed{};
    std::uint64_t server_resume{};
    std::uint64_t client_resume{};
    bool client_resumed{};
    std::uint32_t submitted{}, received{}, responded{}, cancelled{}, expired{}, late{};
    std::uint32_t sent_responses{}, omitted{}, collected{}, callbacks{}, timer_callbacks{};
    std::uint32_t send_rejected{}, response_full{}, wake_writes{}, wake_reads{}, cycles{};
    std::uint32_t max_dispatch{}, maximum_threads{}, modified_watches{};
    std::uint64_t request_bytes{}, response_bytes{};
    rusage before{};

    static void source(aeolus::source_id, aeolus::event_mask, void* raw) noexcept
    {
        auto& self = *static_cast<session*>(raw);
        self.continuation_pending = false;
        ++self.callbacks;
        self.progress();
    }
    static void tick(const aeolus::timer_event& event, void* raw) noexcept
    {
        auto& self = *static_cast<session*>(raw);
        CHECK(event.id == self.timer && event.actual_ns >= event.scheduled_ns);
        self.timer = {};
        self.armed_deadline = 0;
        ++self.timer_callbacks;
        self.progress();
    }
    void reschedule()
    {
        continuation_pending = true;
        if (integrated)
            CHECK(executor.notify(continuation) == aeolus::status::ok);
    }
    void notify()
    {
        notification_pending = true;
    }
    void flush_notifications()
    {
        if (notification_pending)
        {
            CHECK(connection.notify_peer() == ipc_status::ok);
            ++wake_writes;
            notification_pending = false;
        }
    }
    std::uint64_t desired_deadline() const
    {
        auto next = start + k_watchdog;
        if (!server && client_resume != 0 && !client_resumed)
            next = std::min(next, client_resume);
        if (server && server_resume != 0 && !server_resumed)
            next = std::min(next, server_resume);
        if (idle_deadline != 0)
            next = std::min(next, idle_deadline);
        if (rpc)
            for (const auto& item : tickets)
                if (item.live && rpc->poll(item.key).status == rpc_status::pending)
                    next = std::min(next, item.deadline);
        return next;
    }
    void update_timer()
    {
        if (!integrated || done)
            return;
        const auto desired = desired_deadline();
        if (timer.valid() && armed_deadline == desired)
            return;
        if (timer.valid())
        {
            CHECK(executor.cancel_timer(timer) == aeolus::status::ok);
            ++timer_cancels;
        }
        const auto result =
            executor.register_timer(desired, 0, aeolus::timer_policy::one_shot, tick, this);
        CHECK(result.ok());
        timer = result.value();
        armed_deadline = desired;
        ++timer_arms;
    }
    void sync_watch(std::size_t index, int fd, aeolus::event_mask interest)
    {
        auto& slot = descriptors[index];
        if (slot.id.valid() && (slot.fd != fd || interest == 0))
        {
            CHECK(reactor.unwatch_fd(slot.id) == aeolus::status::ok);
            slot = {};
        }
        if (fd < 0 || interest == 0)
            return;
        if (!slot.id.valid())
        {
            const auto added = reactor.watch_fd(fd, interest, source, this);
            CHECK(added.ok());
            slot = {added.value(), fd, interest};
        }
        else if (slot.interest != interest)
        {
            CHECK(reactor.modify_fd(slot.id, interest) == aeolus::status::ok);
            slot.interest = interest;
            ++modified_watches;
        }
    }
    void update_watches()
    {
        if (!integrated)
            return;
        const auto native = connection.control_events();
        aeolus::event_mask interest = 0;
        if ((native & POLLIN) != 0)
            interest |= aeolus::events::k_readable;
        if ((native & POLLOUT) != 0)
            interest |= aeolus::events::k_writable;
        sync_watch(
            0, server && connection.state() == ipc_state::closed ? listener.native_handle() : -1,
            aeolus::events::k_readable);
        // Once application shutdown completes, no watcher may outlive its fd.
        sync_watch(1, connection.control_handle(), interest);
        sync_watch(2, connection.wake_handle(), aeolus::events::k_readable);
    }
    void begin(const char* name)
    {
        untraced();
        CHECK(entries("/proc/self/task") == 1);
        CHECK(::getrusage(RUSAGE_SELF, &before) == 0);
        if (integrated)
        {
            aeolus::executor_config config;
            config.max_sources = 8;
            config.max_work_items = 0; // Coalesced readiness only: no deferred payload/work queue.
            config.max_timers = 2;
            config.sync = synchronization.ops();
            config.clock = aeolus::linux_platform::monotonic_clock_ops();
            config.wait = reactor.ops();
            CHECK(executor.init(config, storage) == aeolus::status::ok);
            CHECK(reactor.init(executor, watches) == aeolus::status::ok);
            const auto registered = executor.register_source(source, this);
            CHECK(registered.ok());
            continuation = registered.value();
            update_timer();
            const auto probe = executor.register_timer(start + k_watchdog, 0,
                                                       aeolus::timer_policy::one_shot, tick, this);
            CHECK(probe.ok());
            const auto exhausted = executor.register_timer(
                start + k_watchdog, 0, aeolus::timer_policy::one_shot, tick, this);
            CHECK(!exhausted.ok() && exhausted.error() == aeolus::status::capacity_exhausted);
            CHECK(executor.cancel_timer(probe.value()) == aeolus::status::ok);
        }
        if (server)
            CHECK(listener.open(name) == ipc_status::ok);
        else
            CHECK(connection.start_connect(name, k_capacity, {}, start + k_watchdog) ==
                  ipc_status::pending);
        update_watches();
    }
    bool flush_result()
    {
        if (!retained)
            return true;
        const auto status =
            send_response(connection.sender(ipc_wake_mode::caller_managed), connection.generation(),
                          k_contract, retained_key, 7, retained_result);
        if (status == error::full)
        {
            ++response_full;
            return false;
        }
        CHECK(status == error::ok);
        response_bytes += 52;
        ++sent_responses;
        retained = false;
        notify();
        return true;
    }
    void receive_messages()
    {
        unsigned drained = 0;
        std::array<std::uint8_t, 64> frame{};
        for (; drained < 2; ++drained)
        {
            if (server && !flush_result())
                break;
            const auto message = connection.receive(frame);
            if (message.status == shared_status::empty)
                break;
            if (message.status == shared_status::closed)
            {
                incoming_closed = true;
                break;
            }
            CHECK(message.status == shared_status::ok && message.contract_id == k_contract);
            if (server)
            {
                CHECK(message.size == 48);
                const auto request = decode_request({frame.data(), message.size});
                CHECK(request.status == rpc_status::ok);
                const auto sequence = get(request.payload);
                CHECK(sequence == received && sequence < k_total);
                ++received;
                request_bytes += message.size;
                if (sequence % 16 == 15)
                    ++omitted; // Explicit service no-response case exercises caller deadlines.
                else
                {
                    retained_key = request.key;
                    put(retained_result, sequence * 2 + 1);
                    retained = true;
                }
            }
            else
            {
                CHECK(message.size == 52);
                ++received;
                response_bytes += message.size;
                const auto accepted =
                    rpc->accept_response(k_contract, {frame.data(), message.size});
                if (accepted != rpc_status::ok)
                {
                    CHECK(accepted == rpc_status::late_response ||
                          accepted == rpc_status::unknown_request);
                    // The only rejected replies permitted here belong to locally cancelled work.
                    const auto prefix = decode_request({frame.data(), 16});
                    CHECK(prefix.status == rpc_status::ok);
                    bool known = false;
                    for (const auto key : cancelled_keys)
                        known = known || (key.id == prefix.key.id &&
                                          key.generation == prefix.key.generation);
                    CHECK(known);
                    ++late;
                }
            }
        }
        if (drained != 0)
            notify(); // Space-available wake after bounded draining; no empty-snapshot suppression.
        if (drained == 2)
            reschedule(); // Remaining shared messages cannot depend on another edge/wake.
    }
    void client_work(std::uint64_t current)
    {
        CHECK(rpc->expire(current) == rpc_status::ok);
        for (auto& item : tickets)
        {
            if (!item.live)
                continue;
            const auto state = rpc->poll(item.key);
            if (state.status == rpc_status::pending)
                continue;
            std::array<std::uint8_t, 32> response{};
            const auto terminal = rpc->take(item.key, response);
            CHECK(terminal.status == rpc_status::ok);
            if (item.sequence % 16 == 14)
                CHECK(terminal.state == rpc_state::cancelled);
            else if (item.sequence % 16 == 15)
            {
                CHECK(terminal.state == rpc_state::timed_out);
                ++expired;
            }
            else
            {
                CHECK(terminal.state == rpc_state::responded && terminal.remote_status == 7);
                CHECK(get(response) == item.sequence * 2 + 1);
                ++responded;
            }
            ++collected;
            item.live = false;
        }
        unsigned sent = 0;
        const unsigned submit_budget = initial_client_batch ? 8U : 2U;
        for (auto& item : tickets)
        {
            if (item.live || submitted == k_total || sent == submit_budget)
                continue;
            std::array<std::uint8_t, 32> request{};
            put(request, submitted);
            const auto deadline = current + (submitted % 16 == 15 ? 5000000ULL : 2000000000ULL);
            const auto result = rpc->submit(k_contract, request, {true, deadline});
            if (result.status == rpc_status::transport_rejected)
            {
                CHECK(result.transport_status == error::full);
                ++send_rejected;
                break;
            }
            CHECK(result.status == rpc_status::ok);
            item = {result.key, submitted, true, deadline};
            if (submitted % 16 == 14)
            {
                CHECK(rpc->cancel(result.key) == rpc_status::ok);
                cancelled_keys[cancelled++] = result.key;
            }
            ++submitted;
            ++sent;
            request_bytes += 48;
        }
        initial_client_batch = false;
        if (sent != 0)
        {
            notify();
            reschedule();
        }
    }
    void progress()
    {
        if (done)
            return;
        ++progress_calls;
        const auto wakes_before = wake_writes;
        const auto current = now();
        CHECK(current - start < k_watchdog);
        maximum_threads = static_cast<std::uint32_t>(entries("/proc/self/task"));
        CHECK(maximum_threads == 1);
        if (server && connection.state() == ipc_state::closed)
            CHECK(listener.accept(connection, {k_capacity, 77}, {}, start + k_watchdog) ==
                  ipc_status::pending);
        if (connection.state() != ipc_state::closed)
        {
            // A normal peer close is allowed only after all expected messages were received.
            const auto status = connection.progress(current);
            if (status == ipc_status::peer_closed)
            {
                CHECK(shutdown_sent &&
                      ((server && received == k_total) || (!server && collected == k_total)));
                done = true;
                return;
            }
            CHECK(status == ipc_status::ok || status == ipc_status::pending);
        }
        if (connection.state() == ipc_state::ready)
        {
            CHECK(connection.peer().uid == ::geteuid() && connection.peer().pid != ::getpid());
            if (!server && !initialized_rpc)
            {
                rpc.emplace(connection.sender(ipc_wake_mode::caller_managed), pending);
                initialized_rpc = true;
                client_resume = current + 100000000;
            }
            const auto wake = connection.consume_wake();
            ++wake_reads;
            CHECK(wake == ipc_status::ok || wake == ipc_status::pending);
            first_peer_wake = first_peer_wake || wake == ipc_status::ok;
            if (server && server_resume == 0)
                server_resume = current + 5000000;
            // A five-ms modeled processing stall fills the bounded request lane.
            // Wake credits still drain; the already registered timer resumes work.
            if (server && server_resume != 0 && current >= server_resume)
                server_resumed = true;
            if (!server && client_resume != 0 && current >= client_resume)
                client_resumed = true;
            if ((!server && client_resumed) || (server && first_peer_wake && server_resumed))
                receive_messages();
            if (server)
            {
                if (flush_result() && received == k_total && !shutdown_sent)
                {
                    const auto closed = connection.shutdown_send();
                    CHECK(closed.publication == shared_status::ok &&
                          closed.notification == ipc_status::ok);
                    ++wake_writes;
                    notification_pending =
                        false; // shutdown wake also covers this activation's data/space.
                    shutdown_sent = true;
                }
                done = shutdown_sent && incoming_closed;
            }
            else
            {
                client_work(current);
                if (collected == k_total && incoming_closed && idle_deadline == 0)
                {
                    idle_deadline = current + k_idle;
                    idle_timer_start = timer_callbacks;
                    idle_source_start = callbacks;
                    idle_loop_start = cycles;
                }
                if (idle_deadline != 0 && current >= idle_deadline && !shutdown_sent)
                {
                    idle_timer_callbacks = timer_callbacks - idle_timer_start;
                    idle_source_callbacks = callbacks - idle_source_start;
                    idle_wait_cycles = cycles - idle_loop_start;
                    idle_elapsed = current - (idle_deadline - k_idle);
                    CHECK(idle_timer_callbacks == 1 && idle_elapsed >= k_idle);
                    const auto closed = connection.shutdown_send();
                    CHECK(closed.publication == shared_status::ok &&
                          closed.notification == ipc_status::ok);
                    ++wake_writes;
                    notification_pending =
                        false; // shutdown wake also covers this activation's data/space.
                    shutdown_sent = true;
                    done = true;
                }
            }
        }
        flush_notifications();
        CHECK(wake_writes - wakes_before <= 1);
        max_wakes_per_progress = std::max(max_wakes_per_progress, wake_writes - wakes_before);
        update_watches();
        update_timer();
    }
    void loop()
    {
        while (!done)
        {
            ++cycles;
            if (integrated)
            {
                CHECK(reactor.poll_ready_fds() == aeolus::status::ok);
                const auto result = executor.run_once(aeolus::execution_policy::bounded(4));
                CHECK(result.code == aeolus::status::ok ||
                      result.code == aeolus::status::budget_exhausted);
                CHECK(result.operations_executed <= 4);
                if (result.operations_executed > max_dispatch)
                    max_dispatch = result.operations_executed;
            }
            else
            {
                pollfd fds[3]{{server && connection.state() == ipc_state::closed
                                   ? listener.native_handle()
                                   : -1,
                               POLLIN, 0},
                              {connection.control_events() ? connection.control_handle() : -1,
                               connection.control_events(), 0},
                              {connection.wake_handle(), POLLIN, 0}};
                const auto current = now();
                const auto deadline = desired_deadline();
                const auto timeout =
                    continuation_pending || current >= deadline
                        ? 0
                        : static_cast<int>((deadline - current + 999999) / 1000000);
                const bool continued = continuation_pending;
                const int ready = ::poll(fds, 3, timeout);
                CHECK(ready >= 0);
                continuation_pending = false;
                if (now() >= deadline)
                    ++timer_callbacks;
                else if (ready == 0 && !continued)
                    continue;
                if (ready > 0 || continued)
                    ++callbacks;
                progress();
            }
        }
        if (server)
            CHECK(received == k_total && sent_responses == 120 && omitted == 8 && !retained &&
                  response_full > 0);
        else
            CHECK(submitted == k_total && collected == k_total && responded == 112 &&
                  cancelled == 8 && expired == 8 && received == 120 && late == 8 &&
                  send_rejected > 0);
    }
    void finish()
    {
        const auto stats = executor.stats();
        if (integrated)
            CHECK(stats.timers_fired > 0 && stats.notifications_dispatched > 0);
        if (integrated)
        {
            if (timer.valid())
            {
                CHECK(executor.cancel_timer(timer) == aeolus::status::ok);
                ++timer_cancels;
            }
            for (auto& slot : descriptors)
                if (slot.id.valid())
                    CHECK(reactor.unwatch_fd(slot.id) == aeolus::status::ok);
            CHECK(executor.unregister_source(continuation) == aeolus::status::ok);
            CHECK(reactor.deinit() == aeolus::status::ok);
            CHECK(executor.deinit() == aeolus::status::ok);
        }
        if (rpc)
            rpc->shutdown();
        connection.close();
        listener.close();
        CHECK(entries("/proc/self/task") == 1);
        rusage after{};
        CHECK(::getrusage(RUSAGE_SELF, &after) == 0);
        std::printf(
            "{\"mode\":\"%s\",\"role\":\"%s\",\"pid\":%d,\"threads\":1,\"submitted\":%u,"
            "\"received\":%u,\"responded\":%u,\"cancelled\":%u,\"timed_out\":%u,\"late\":%"
            "u,\"collected\":%u,\"server_sent\":%u,\"server_omitted\":%u,\"send_full\":%u,"
            "\"response_full\":%u,\"wake_write_calls\":%u,\"wake_read_calls\":%u,\"request_"
            "transport_bytes\":%llu,\"response_transport_bytes\":%llu,\"source_callbacks\":"
            "%u,\"timer_callbacks\":%u,\"loop_cycles\":%u,\"max_dispatch\":%u,\"modified_"
            "watches\":%u,\"aeolus_work_accepted\":%llu,\"aeolus_notifications\":%llu,"
            "\"aeolus_timers\":%llu,\"voluntary_switches\":%ld,\"involuntary_switches\":%"
            "ld,\"max_rss_kib\":%ld,\"elapsed_ns\":%llu,\"aeolus_storage_bytes\":%zu,"
            "\"pending_storage_bytes\":%zu,\"connection_bytes\":%zu,"
            "\"timer_arms\":%u,\"timer_cancels\":%u,\"progress_calls\":%u,"
            "\"idle_duration_ns\":%llu,\"idle_timer_callbacks\":%u,\"idle_source_callbacks\":%u,"
            "\"idle_elapsed_ns\":%llu,\"idle_wait_cycles\":%u,\"max_wakes_per_progress\":%u}\n",
            integrated ? "aeolus" : "standalone", server ? "server" : "client", ::getpid(),
            submitted, received, responded, cancelled, expired, late, collected, sent_responses,
            omitted, send_rejected, response_full, wake_writes, wake_reads,
            static_cast<unsigned long long>(request_bytes),
            static_cast<unsigned long long>(response_bytes), callbacks, timer_callbacks, cycles,
            max_dispatch, modified_watches, static_cast<unsigned long long>(stats.accepted_work),
            static_cast<unsigned long long>(stats.notifications_dispatched),
            static_cast<unsigned long long>(stats.timers_fired), after.ru_nvcsw - before.ru_nvcsw,
            after.ru_nivcsw - before.ru_nivcsw, after.ru_maxrss,
            static_cast<unsigned long long>(now() - start), sizeof(storage), sizeof(pending),
            sizeof(connection), timer_arms, timer_cancels, progress_calls,
            static_cast<unsigned long long>(server ? 0 : k_idle), idle_timer_callbacks,
            idle_source_callbacks, static_cast<unsigned long long>(idle_elapsed), idle_wait_cycles,
            max_wakes_per_progress);
        CHECK(stats.accepted_work == 0);
        std::fflush(stdout);
    }
};
} // namespace

int main(int argc, char** argv)
{
    CHECK(argc == 2 || argc == 4);
    CHECK(std::strcmp(argv[1], "aeolus") == 0 || std::strcmp(argv[1], "standalone") == 0);
    ::alarm(15); // Fail-stop watchdog, not injected EINTR qualification.
    errno = 0;
    const int old_priority = ::getpriority(PRIO_PROCESS, 0);
    CHECK(errno == 0 && ::setpriority(PRIO_PROCESS, 0, old_priority < 10 ? 10 : old_priority) == 0);
    const auto descriptors = entries("/proc/self/fd");
    session state;
    state.integrated = std::strcmp(argv[1], "aeolus") == 0;
    state.server = argc == 2;
    char name[80]{};
    if (state.server)
        CHECK(std::snprintf(name, sizeof(name), "aether-aeolus-%d", ::getpid()) > 0);
    else
    {
        CHECK(::prctl(PR_SET_PDEATHSIG, SIGKILL) == 0);
        CHECK(::getppid() != 1);
        CHECK(std::strlen(argv[3]) < sizeof(name));
        std::strcpy(name, argv[3]);
    }
    state.begin(name);
    pid_t child = -1;
    if (state.server)
    {
        child = ::fork();
        CHECK(child >= 0);
        if (child == 0)
        {
            ::execl(argv[0], argv[0], argv[1], "client", name, static_cast<char*>(nullptr));
            std::_Exit(127);
        }
    }
    state.loop();
    state.finish();
    CHECK(entries("/proc/self/fd") == descriptors);
    if (state.server)
    {
        int status = 0;
        CHECK(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
              WEXITSTATUS(status) == 0);
        std::puts("PASS: bounded two-process RPC with exact terminal accounting and fd recovery");
    }
}

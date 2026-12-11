// SPDX-License-Identifier: MIT
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <aether/core/rpc.hpp>
#include <aether/transports/shared_sender.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <sched.h>
#include <span>
#include <string_view>
#include <time.h>

namespace core = aether::core;
namespace transport = aether::transports;
namespace
{
constexpr std::uint32_t contract = 42;
constexpr std::size_t max_window = 64;
enum class mode
{
    aether,
    direct,
    seqpacket,
    rpc
};
void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "benchmark failed: %s (errno=%d)\n", message, errno);
        std::exit(1);
    }
}
int tracer_pid()
{
    FILE* status = std::fopen("/proc/self/status", "r");
    require(status != nullptr, "open process status");
    char line[256];
    int tracer = -1;
    while (std::fgets(line, sizeof(line), status) != nullptr)
        if (std::sscanf(line, "TracerPid: %d", &tracer) == 1)
            break;
    std::fclose(status);
    require(tracer == 0, "timing under a tracer is not qualified");
    return tracer;
}
std::uint64_t now()
{
    timespec time{};
    require(clock_gettime(CLOCK_MONOTONIC_RAW, &time) == 0, "clock_gettime");
    return static_cast<std::uint64_t>(time.tv_sec) * 1000000000ULL +
           static_cast<std::uint64_t>(time.tv_nsec);
}
void* mapping(std::size_t size)
{
    void* result = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    require(result != MAP_FAILED, "mmap");
    std::memset(result, 0, size); // Fault shared measurement pages before timed phases.
    return result;
}
void affinity(int cpu)
{
    if (cpu < 0)
        return;
    require(cpu < CPU_SETSIZE, "CPU index outside cpu_set_t");
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(static_cast<std::size_t>(cpu), &set);
    require(sched_setaffinity(0, sizeof(set), &set) == 0, "requested affinity unavailable");
}
void put(std::uint8_t* bytes, std::uint64_t value)
{
    for (unsigned i = 0; i < 8; ++i)
        bytes[i] = static_cast<std::uint8_t>(value >> (8U * i));
}
std::uint64_t get(const std::uint8_t* bytes)
{
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= static_cast<std::uint64_t>(bytes[i]) << (8U * i);
    return value;
}
void prepare(std::span<std::uint8_t> bytes, std::uint64_t sequence)
{
    put(bytes.data(), sequence);
    for (std::size_t i = 16; i < bytes.size(); ++i)
        bytes[i] = static_cast<std::uint8_t>((sequence * 13U + i * 7U) & 255U);
}
void validate(std::span<const std::uint8_t> bytes, std::uint64_t sequence)
{
    require(get(bytes.data()) == sequence && get(bytes.data() + 8) != 0, "sequence/timestamp");
    for (std::size_t i = 16; i < bytes.size(); ++i)
        require(bytes[i] == static_cast<std::uint8_t>((sequence * 13U + i * 7U) & 255U),
                "payload byte");
}
struct counters
{
    std::uint64_t wake_reads{}, wake_writes{}, socket_sends{}, socket_receives{}, eintr{};
    std::uint64_t published_bytes{}, received_bytes{};
};
struct alignas(64) direct_slot
{
    std::atomic<std::uint32_t> full{0};
    std::uint8_t payload[64]{};
};
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
struct sample
{
    std::uint64_t sent{}, received{}, reply_sent{}, arrived{}, completed{};
    int parent_cpu{}, child_cpu{};
};
struct child_report
{
    rusage start{}, finish{};
    counters operations{};
    cpu_set_t allowed{};
    int nice_value{};
};
struct endpoint
{
    mode kind;
    transport::shared_channel outgoing, incoming;
    direct_slot* direct_out{};
    direct_slot* direct_in{};
    int wake_out{-1}, wake_in{-1}, socket{-1};
    std::uint64_t credits{};
    counters operations{};
    explicit endpoint(mode value)
        : kind(value)
    {
    }

    void notify()
    {
        const std::uint64_t value = 1;
        ssize_t result;
        do
        {
            ++operations.wake_writes;
            result = write(wake_out, &value, sizeof(value));
            if (result < 0 && errno == EINTR)
                ++operations.eintr;
        } while (result < 0 && errno == EINTR);
        require(result == static_cast<ssize_t>(sizeof(value)), "eventfd write");
    }
    void wait()
    {
        if (credits == 0)
        {
            std::uint64_t value{};
            ssize_t result;
            do
            {
                ++operations.wake_reads;
                result = read(wake_in, &value, sizeof(value));
                if (result < 0 && errno == EINTR)
                    ++operations.eintr;
            } while (result < 0 && errno == EINTR);
            require(result == static_cast<ssize_t>(sizeof(value)) && value != 0, "eventfd read");
            credits = value;
        }
        --credits;
    }
    void send(std::span<const std::uint8_t> bytes)
    {
        if (kind == mode::seqpacket)
        {
            ssize_t result;
            do
            {
                ++operations.socket_sends;
                result = ::send(socket, bytes.data(), bytes.size(), MSG_NOSIGNAL);
                if (result < 0 && errno == EINTR)
                    ++operations.eintr;
            } while (result < 0 && errno == EINTR);
            require(result == static_cast<ssize_t>(bytes.size()), "seqpacket send");
        }
        else
        {
            if (kind == mode::direct)
            {
                require(bytes.size() == 64 && direct_out->full.load(std::memory_order_acquire) == 0,
                        "direct slot full");
                std::memcpy(direct_out->payload, bytes.data(), bytes.size());
                direct_out->full.store(1, std::memory_order_release);
            }
            else
                require(outgoing.send(contract, bytes) == transport::shared_status::ok,
                        "Aether send");
            notify();
        }
        operations.published_bytes += bytes.size();
    }
    std::size_t receive(std::span<std::uint8_t> bytes)
    {
        std::size_t size = 0;
        if (kind == mode::seqpacket)
        {
            ssize_t result;
            do
            {
                ++operations.socket_receives;
                result = ::recv(socket, bytes.data(), bytes.size(), MSG_TRUNC);
                if (result < 0 && errno == EINTR)
                    ++operations.eintr;
            } while (result < 0 && errno == EINTR);
            require(result == 64, "seqpacket receive size");
            size = 64;
        }
        else
        {
            wait();
            if (kind == mode::direct)
            {
                require(direct_in->full.load(std::memory_order_acquire) == 1, "direct slot empty");
                std::memcpy(bytes.data(), direct_in->payload, 64);
                direct_in->full.store(0, std::memory_order_release);
                size = 64;
            }
            else
            {
                const auto result = incoming.receive(bytes);
                require(result.status == transport::shared_status::ok &&
                            result.contract_id == contract,
                        "Aether receive");
                size = result.size;
            }
        }
        operations.received_bytes += size;
        return size;
    }
    core::message_sender sender()
    {
        return {this, [](void*) noexcept { return std::uint64_t{1}; },
                [](void* context, std::uint64_t generation, std::uint32_t identity,
                   std::span<const std::uint8_t> bytes) noexcept
                {
                    require(generation == 1 && identity == contract, "RPC sender routing");
                    static_cast<endpoint*>(context)->send(bytes);
                    return core::error::ok;
                }};
    }
};
double cpu_seconds(const timeval& value)
{
    return static_cast<double>(value.tv_sec) + static_cast<double>(value.tv_usec) / 1000000.0;
}
void usage_json(FILE* output, const rusage& start, const rusage& finish, const cpu_set_t& allowed,
                int priority)
{
    std::fprintf(
        output,
        "{\"user_seconds\":%.9f,\"system_seconds\":%.9f,\"voluntary_context_switches\":%ld,"
        "\"involuntary_context_switches\":%ld,\"minor_faults\":%ld,\"major_faults\":%ld,\"max_rss_"
        "kib_start\":%ld,\"max_rss_kib_finish\":%ld,\"nice\":%d,\"affinity\":[",
        cpu_seconds(finish.ru_utime) - cpu_seconds(start.ru_utime),
        cpu_seconds(finish.ru_stime) - cpu_seconds(start.ru_stime),
        finish.ru_nvcsw - start.ru_nvcsw, finish.ru_nivcsw - start.ru_nivcsw,
        finish.ru_minflt - start.ru_minflt, finish.ru_majflt - start.ru_majflt, start.ru_maxrss,
        finish.ru_maxrss, priority);
    bool first = true;
    for (std::size_t i = 0; i < CPU_SETSIZE; ++i)
    {
        if (CPU_ISSET(i, &allowed))
        {
            std::fprintf(output, "%s%zu", first ? "" : ",", i);
            first = false;
        }
    }
    std::fprintf(output, "]}");
}
void counters_json(FILE* output, const counters& value)
{
    std::fprintf(output,
                 "{\"eventfd_read_calls\":%llu,\"eventfd_write_calls\":%llu,\"socket_send_calls\":%"
                 "llu,\"socket_recv_calls\":%llu,\"eintr_retries\":%llu,\"published_transport_"
                 "bytes\":%llu,\"received_transport_bytes\":%llu}",
                 static_cast<unsigned long long>(value.wake_reads),
                 static_cast<unsigned long long>(value.wake_writes),
                 static_cast<unsigned long long>(value.socket_sends),
                 static_cast<unsigned long long>(value.socket_receives),
                 static_cast<unsigned long long>(value.eintr),
                 static_cast<unsigned long long>(value.published_bytes),
                 static_cast<unsigned long long>(value.received_bytes));
}
std::size_t number(const char* text)
{
    char* end{};
    const auto value = std::strtoull(text, &end, 10);
    require(end != text && *end == '\0' && value <= 1000000, "numeric argument");
    return static_cast<std::size_t>(value);
}
} // namespace

int main(int argc, char** argv)
{
    require(argc == 8, "usage: MODE WARMUP SAMPLES WINDOW PARENT_CPU CHILD_CPU OUTPUT_PREFIX");
    const std::string_view name(argv[1]);
    require(name == "aether" || name == "direct" || name == "seqpacket" || name == "rpc", "mode");
    const mode kind = name == "aether"   ? mode::aether
                      : name == "direct" ? mode::direct
                      : name == "rpc"    ? mode::rpc
                                         : mode::seqpacket;
    const std::size_t warmup = number(argv[2]), count = number(argv[3]), window = number(argv[4]);
    require(count > 0 && window > 0 && window <= max_window && (kind == mode::rpc || window == 1),
            "sample/window bounds");
    const int parent_cpu = std::strcmp(argv[5], "-1") == 0 ? -1 : static_cast<int>(number(argv[5]));
    const int child_cpu = std::strcmp(argv[6], "-1") == 0 ? -1 : static_cast<int>(number(argv[6]));
    errno = 0;
    const int old_priority = getpriority(PRIO_PROCESS, 0);
    require(errno == 0 && setpriority(PRIO_PROCESS, 0, std::min(19, old_priority + 10)) == 0,
            "lower scheduling priority");
    alarm(60); // Finite failure exit even if a peer stops making progress.
    auto* samples = static_cast<sample*>(mapping(sizeof(sample) * (warmup + count)));
    for (std::size_t i = 0; i < warmup + count; ++i)
        new (samples + i) sample{};
    auto* report = new (mapping(sizeof(child_report))) child_report{};
    std::uint32_t lane_capacity = 1;
    if (kind == mode::rpc)
        while (lane_capacity < window)
            lane_capacity *= 2;
    const auto region = transport::shared_region_size(lane_capacity);
    require(region.status == transport::shared_status::ok, "region size");
    const std::size_t stride = (region.bytes + transport::k_shared_alignment - 1) /
                               transport::k_shared_alignment * transport::k_shared_alignment;
    const std::size_t transport_bytes = kind == mode::direct      ? 2 * sizeof(direct_slot)
                                        : kind == mode::seqpacket ? 0
                                                                  : 2 * stride;
    auto* memory =
        static_cast<std::byte*>(transport_bytes == 0 ? nullptr : mapping(transport_bytes));
    direct_slot* direct[2]{};
    if (kind == mode::direct)
    {
        direct[0] = new (memory) direct_slot{};
        direct[1] = new (memory + sizeof(direct_slot)) direct_slot{};
    }
    else if (kind != mode::seqpacket)
    {
        require(transport::initialize_shared_region({memory, region.bytes}, lane_capacity, 1) ==
                    transport::shared_status::ok,
                "initialize request region");
        require(transport::initialize_shared_region({memory + stride, region.bytes}, lane_capacity,
                                                    1) == transport::shared_status::ok,
                "initialize response region");
    }
    int wake[2]{-1, -1}, sockets[2]{-1, -1}, ready[2];
    int socket_send_buffer = 0, socket_receive_buffer = 0;
    if (kind == mode::seqpacket)
    {
        require(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sockets) == 0,
                "socketpair setup");
        socklen_t length = sizeof(int);
        require(getsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF, &socket_send_buffer, &length) == 0,
                "socket send buffer config");
        length = sizeof(int);
        require(getsockopt(sockets[0], SOL_SOCKET, SO_RCVBUF, &socket_receive_buffer, &length) == 0,
                "socket receive buffer config");
    }
    else
    {
        wake[0] = eventfd(0, EFD_CLOEXEC);
        wake[1] = eventfd(0, EFD_CLOEXEC);
        require(wake[0] >= 0 && wake[1] >= 0, "eventfd setup");
    }
    require(pipe(ready) == 0, "ready pipe setup");
    const pid_t child = fork();
    require(child >= 0, "fork");
    endpoint side{kind};
    const bool server = child == 0;
    static_cast<void>(tracer_pid());
    affinity(server ? child_cpu : parent_cpu);
    cpu_set_t allowed;
    require(sched_getaffinity(0, sizeof(allowed), &allowed) == 0, "get affinity");
    const std::size_t outgoing_index = server ? 1 : 0;
    side.wake_out = wake[outgoing_index];
    side.wake_in = wake[1 - outgoing_index];
    side.socket = sockets[server ? 1 : 0];
    if (kind == mode::seqpacket)
        require(close(sockets[server ? 0 : 1]) == 0, "close unused socket endpoint");
    side.direct_out = direct[outgoing_index];
    side.direct_in = direct[1 - outgoing_index];
    if (kind == mode::aether || kind == mode::rpc)
    {
        require(side.outgoing.attach({memory + outgoing_index * stride, region.bytes}, 1) ==
                    transport::shared_status::ok,
                "attach outgoing");
        require(side.incoming.attach({memory + (1 - outgoing_index) * stride, region.bytes}, 1) ==
                    transport::shared_status::ok,
                "attach incoming");
    }
    if (server)
    {
        alarm(60);
        close(ready[0]);
        const char marker = 'R';
        require(write(ready[1], &marker, 1) == 1, "ready write");
        close(ready[1]);
        std::uint8_t bytes[64]{};
        for (std::size_t i = 0; i < warmup + count; ++i)
        {
            if (i == warmup)
            {
                require(getrusage(RUSAGE_SELF, &report->start) == 0, "server usage start");
                side.operations = {};
            }
            const auto size = side.receive(bytes);
            samples[i].received = now();
            samples[i].child_cpu = sched_getcpu();
            if (kind == mode::rpc)
            {
                const auto request = core::decode_request({bytes, size});
                require(request.status == core::rpc_status::ok && request.payload.size() == 32,
                        "RPC request");
                validate(request.payload, i);
                samples[i].reply_sent = now();
                require(core::send_response(side.sender(), 1, contract, request.key, 0,
                                            request.payload) == core::error::ok,
                        "RPC response");
            }
            else
            {
                require(size == 64, "raw request size");
                validate({bytes, size}, i);
                samples[i].reply_sent = now();
                side.send({bytes, size});
            }
        }
        require(getrusage(RUSAGE_SELF, &report->finish) == 0, "server usage end");
        report->operations = side.operations;
        report->allowed = allowed;
        report->nice_value = getpriority(PRIO_PROCESS, 0);
        _exit(0);
    }
    close(ready[1]);
    char marker{};
    require(read(ready[0], &marker, 1) == 1 && marker == 'R', "ready read");
    close(ready[0]);
    std::unique_ptr<core::pending_request[]> pending(
        kind == mode::rpc ? new core::pending_request[window] : nullptr);
    core::rpc_tracker tracker(side.sender(), {pending.get(), kind == mode::rpc ? window : 0});
    std::array<core::request_key, max_window> tickets{};
    std::uint8_t requests[max_window][64]{};
    rusage before{}, after{};
    std::uint64_t start{}, finish{};
    for (unsigned phase = 0; phase < 2; ++phase)
    {
        const std::size_t phase_count = phase == 0 ? warmup : count;
        const std::size_t offset = phase == 0 ? 0 : warmup;
        if (phase == 1)
        {
            side.operations = {};
            require(getrusage(RUSAGE_SELF, &before) == 0, "client usage start");
            start = now();
        }
        for (std::size_t base = 0; base < phase_count; base += window)
        {
            const std::size_t batch = std::min(window, phase_count - base);
            for (std::size_t j = 0; j < batch; ++j)
            {
                const std::size_t index = offset + base + j;
                const std::size_t size = kind == mode::rpc ? 32 : 64;
                prepare({requests[j], size}, index);
                samples[index].sent = now();
                put(requests[j] + 8, samples[index].sent);
                if (kind == mode::rpc)
                {
                    const auto sent = tracker.submit(contract, {requests[j], size});
                    require(sent.status == core::rpc_status::ok, "RPC submit");
                    tickets[j] = sent.key;
                }
                else
                    side.send({requests[j], size});
            }
            for (std::size_t j = 0; j < batch; ++j)
            {
                const std::size_t index = offset + base + j;
                std::uint8_t bytes[64]{};
                auto size = side.receive(bytes);
                samples[index].arrived = now();
                if (kind == mode::rpc)
                {
                    require(tracker.accept_response(contract, {bytes, size}) ==
                                core::rpc_status::ok,
                            "RPC accept response");
                    const auto completion = tracker.take(tickets[j], bytes);
                    require(completion.status == core::rpc_status::ok &&
                                completion.state == core::rpc_state::responded &&
                                completion.remote_status == 0,
                            "RPC collect");
                    size = completion.size;
                }
                samples[index].completed = now();
                samples[index].parent_cpu = sched_getcpu();
                const std::size_t expected = kind == mode::rpc ? 32 : 64;
                require(size == expected && std::memcmp(bytes, requests[j], size) == 0,
                        "complete response bytes");
            }
        }
        if (phase == 1)
        {
            finish = now();
            require(getrusage(RUSAGE_SELF, &after) == 0, "client usage end");
        }
    }
    int status{};
    require(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
            "child completion");
    alarm(0);
    char path[4096];
    require(std::snprintf(path, sizeof(path), "%s.csv", argv[7]) > 0, "CSV path");
    FILE* csv = std::fopen(path, "w");
    require(csv != nullptr, "CSV open");
    std::fprintf(csv, "index,send_ns,receive_ns,reply_send_ns,response_receive_ns,complete_ns,one_"
                      "way_ns,reply_one_way_ns,rtt_or_completion_ns,parent_cpu,child_cpu\n");
    for (std::size_t i = warmup; i < warmup + count; ++i)
    {
        const auto& row = samples[i];
        require(row.received >= row.sent && row.reply_sent >= row.received &&
                    row.arrived >= row.reply_sent && row.completed >= row.arrived,
                "clock/sample order");
        std::fprintf(csv, "%zu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%d,%d\n", i - warmup,
                     static_cast<unsigned long long>(row.sent),
                     static_cast<unsigned long long>(row.received),
                     static_cast<unsigned long long>(row.reply_sent),
                     static_cast<unsigned long long>(row.arrived),
                     static_cast<unsigned long long>(row.completed),
                     static_cast<unsigned long long>(row.received - row.sent),
                     static_cast<unsigned long long>(row.arrived - row.reply_sent),
                     static_cast<unsigned long long>(row.completed - row.sent), row.parent_cpu,
                     row.child_cpu);
    }
    require(std::fclose(csv) == 0, "CSV flush");
    std::snprintf(path, sizeof(path), "%s.json", argv[7]);
    FILE* json = std::fopen(path, "w");
    require(json != nullptr, "JSON open");
    std::fprintf(json,
                 "{\"mode\":\"%s\",\"application_payload_bytes\":%d,\"samples\":%zu,\"warmup\":%zu,"
                 "\"outstanding_window\":%zu,\"pending_capacity\":%zu,\"lane_capacity\":%u,"
                 "\"transport_mapping_bytes\":%zu,\"sample_storage_bytes\":%zu,\"pending_storage_"
                 "bytes\":%zu,\"tracer_pid\":0,\"elapsed_ns\":%llu,\"parent\":",
                 argv[1], kind == mode::rpc ? 32 : 64, count, warmup, window,
                 kind == mode::rpc ? window : 0,
                 kind == mode::seqpacket ? 0
                 : kind == mode::direct  ? 1
                                         : lane_capacity,
                 transport_bytes, sizeof(sample) * (warmup + count),
                 kind == mode::rpc ? sizeof(core::pending_request) * window : 0,
                 static_cast<unsigned long long>(finish - start));
    usage_json(json, before, after, allowed, getpriority(PRIO_PROCESS, 0));
    std::fprintf(json, ",\"child\":");
    usage_json(json, report->start, report->finish, report->allowed, report->nice_value);
    std::fprintf(json, ",\"parent_operations\":");
    counters_json(json, side.operations);
    std::fprintf(json, ",\"child_operations\":");
    counters_json(json, report->operations);
    std::fprintf(json,
                 ",\"socket_send_buffer_bytes\":%d,\"socket_receive_buffer_bytes\":%d,\"parent_"
                 "request_scratch_bytes\":%zu}\n",
                 socket_send_buffer, socket_receive_buffer, sizeof(requests));
    require(std::fclose(json) == 0, "JSON flush");
    return 0;
}

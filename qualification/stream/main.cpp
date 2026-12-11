// SPDX-License-Identifier: MIT
#include <fcntl.h>
#include <unistd.h>

#include <aether/stream.h>
#include <array>
#include <charconv>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <limits>

namespace
{
using monotonic_clock = std::chrono::steady_clock;
constexpr std::size_t k_payload_limit = 128;
constexpr std::size_t k_frame_capacity = AETHER_WIRE_OVERHEAD + k_payload_limit;

struct counters
{
    std::uint64_t operations{};
    std::uint64_t prepared{};
    std::uint64_t accepted{};
    std::uint64_t abandoned{};
    std::uint64_t malformed{};
    std::uint64_t rejected{};
    std::uint64_t interruptions{};
    std::uint64_t backpressure{};
    std::uint64_t offered_bytes{};
    std::uint64_t consumed_bytes{};
    std::uint64_t discarded_partial_bytes{};
    std::uint64_t integrity_failures{};
    std::uint64_t rss_initial{};
    std::uint64_t rss_final{};
    std::uint64_t rss_min{};
    std::uint64_t rss_max{};
};
struct context
{
    aether_stream parser{};
    std::uint8_t storage[k_frame_capacity]{};
    std::uint8_t encoded[k_frame_capacity]{};
    std::uint8_t payload[k_payload_limit]{};
    aether_wire_metadata expected{};
    std::size_t size{};
    std::size_t payload_size{};
    bool pending{};
};
struct options
{
    std::uint64_t seconds{10};
    std::uint64_t seed{1};
    std::uint64_t operations{};
    const char* report{};
};

bool number(const char* text, std::uint64_t& value)
{
    const char* end = text + std::strlen(text);
    const auto result = std::from_chars(text, end, value);
    return result.ec == std::errc{} && result.ptr == end && text != end;
}
bool parse(int argc, char** argv, options& config)
{
    for (int i = 1; i < argc; ++i)
    {
        if (i + 1 >= argc)
        {
            return false;
        }
        const char* argument = argv[i++];
        const char* value = argv[i];
        if (std::strcmp(argument, "--seconds") == 0)
        {
            if (!number(value, config.seconds))
                return false;
        }
        else if (std::strcmp(argument, "--seed") == 0)
        {
            if (!number(value, config.seed))
                return false;
        }
        else if (std::strcmp(argument, "--operations") == 0)
        {
            if (!number(value, config.operations))
                return false;
        }
        else if (std::strcmp(argument, "--report") == 0)
        {
            config.report = value;
        }
        else
        {
            return false;
        }
    }
    return config.seconds != 0 && config.seconds <= 604800 && config.seed != 0;
}

std::uint64_t random_value(std::uint64_t& state)
{
    state ^= state >> 12;
    state ^= state << 25;
    state ^= state >> 27;
    return state * UINT64_C(2685821657736338717);
}

bool rss_kib(std::uint64_t& value, std::uint64_t page_size)
{
    char bytes[128]{};
    const int descriptor = ::open("/proc/self/statm", O_RDONLY | O_CLOEXEC);
    if (descriptor < 0)
        return false;
    const ssize_t count = ::read(descriptor, bytes, sizeof(bytes) - 1);
    const int closed = ::close(descriptor);
    if (count <= 0 || closed != 0)
        return false;
    const char* end = bytes + count;
    std::uint64_t virtual_pages{};
    const auto first = std::from_chars(bytes, end, virtual_pages);
    if (first.ec != std::errc{})
        return false;
    const char* next = first.ptr;
    while (next != end && *next == ' ')
        ++next;
    std::uint64_t resident_pages{};
    const auto second = std::from_chars(next, end, resident_pages);
    if (second.ec != std::errc{} || resident_pages > UINT64_MAX / page_size)
        return false;
    value = resident_pages * page_size / 1024;
    return true;
}

bool sample_memory(counters& stats, std::uint64_t page_size)
{
    std::uint64_t resident{};
    if (!rss_kib(resident, page_size))
        return false;
    stats.rss_final = resident;
    if (resident < stats.rss_min)
        stats.rss_min = resident;
    if (resident > stats.rss_max)
        stats.rss_max = resident;
    return true;
}

bool prepare(context& state, std::uint64_t& random, std::uint64_t identity,
             std::uint64_t generation, counters& stats)
{
    if (state.pending)
        return false;
    state.payload_size = static_cast<std::size_t>(random_value(random) % (k_payload_limit + 1));
    for (std::size_t i = 0; i < state.payload_size; ++i)
    {
        state.payload[i] = static_cast<std::uint8_t>(random_value(random));
    }
    state.expected = {AETHER_WIRE_MESSAGE, generation, identity,
                      static_cast<std::uint32_t>(identity)};
    const auto encoded = aether_wire_encode(state.expected, state.payload, state.payload_size,
                                            state.encoded, sizeof(state.encoded), k_payload_limit);
    if (encoded.status != AETHER_WIRE_OK)
        return false;
    state.size = encoded.size;
    state.pending = true;
    ++stats.prepared;
    return true;
}

bool accept(context& state, const aether_wire_decode_result& frame, counters& stats,
            bool test_backpressure)
{
    if (!state.pending || frame.status != AETHER_WIRE_OK ||
        frame.metadata.kind != state.expected.kind ||
        frame.metadata.generation != state.expected.generation ||
        frame.metadata.correlation != state.expected.correlation ||
        frame.metadata.contract_id != state.expected.contract_id ||
        frame.payload_size != state.payload_size ||
        std::memcmp(frame.payload, state.payload, state.payload_size) != 0)
    {
        return false;
    }
    if (test_backpressure)
    {
        const std::uint8_t byte = 0xff;
        const auto blocked = aether_stream_feed(&state.parser, &byte, 1, 1);
        ++stats.offered_bytes;
        if (blocked.status != AETHER_STREAM_FRAME_READY || blocked.consumed != 0 ||
            blocked.frame.payload != frame.payload || blocked.frame.consumed != frame.consumed)
        {
            return false;
        }
        ++stats.backpressure;
    }
    if (aether_stream_consume(&state.parser) != AETHER_STREAM_PROGRESS)
        return false;
    state.pending = false;
    ++stats.accepted;
    return true;
}

bool feed(context& state, const std::uint8_t* bytes, std::size_t size, std::uint64_t& random,
          counters& stats, bool permit_frame, bool test_backpressure = false)
{
    std::size_t offset = 0;
    while (offset < size)
    {
        const auto desired = static_cast<std::size_t>(1 + random_value(random) % 17);
        const auto chunk = desired < size - offset ? desired : size - offset;
        const auto result = aether_stream_feed(&state.parser, bytes + offset, chunk, chunk);
        stats.offered_bytes += chunk;
        stats.consumed_bytes += result.consumed;
        stats.rejected += result.rejected;
        if (result.consumed == 0 || result.consumed > chunk ||
            result.status == AETHER_STREAM_INVALID_ARGUMENT)
        {
            return false;
        }
        offset += result.consumed;
        if (result.status == AETHER_STREAM_FRAME_READY)
        {
            if (!permit_frame || offset != size ||
                !accept(state, result.frame, stats, test_backpressure))
            {
                return false;
            }
        }
    }
    return true;
}

bool operation(std::array<context, 2>& contexts, std::uint64_t& random, counters& stats,
               const std::uint8_t* corrupt, std::size_t corrupt_size)
{
    const auto choice = random_value(random) % 8;
    const auto selected = static_cast<std::size_t>(random_value(random) % 2);
    context& state = contexts[selected];
    const auto identity = stats.operations * 2 + 1;
    if (choice == 4)
    {
        for (std::size_t i = 0; i < contexts.size(); ++i)
        {
            if (!prepare(contexts[i], random, identity + i, i + 1, stats))
                return false;
            if (!feed(contexts[i], contexts[i].encoded, contexts[i].size / 2, random, stats, false))
                return false;
        }
        for (auto& item : contexts)
        {
            const auto prefix = item.size / 2;
            if (!feed(item, item.encoded + prefix, item.size - prefix, random, stats, true))
                return false;
        }
    }
    else
    {
        if (choice == 5)
        {
            ++stats.malformed;
            if (!feed(state, corrupt, corrupt_size, random, stats, false))
                return false;
        }
        if (choice == 7)
        {
            constexpr std::uint8_t noise[]{0, 255, 'A', 'A', 'T', 0x7f};
            if (!feed(state, noise, sizeof(noise), random, stats, false))
                return false;
        }
        if (!prepare(state, random, identity, selected + 1, stats))
            return false;
        if (choice == 6)
        {
            const auto prefix =
                static_cast<std::size_t>(1 + random_value(random) % (state.size - 1));
            if (!feed(state, state.encoded, prefix, random, stats, false))
                return false;
            stats.discarded_partial_bytes += aether_stream_buffered(&state.parser);
            if (aether_stream_reset(&state.parser) != AETHER_STREAM_PROGRESS)
                return false;
            ++stats.interruptions;
            ++stats.abandoned;
            state.pending = false;
            if (!prepare(state, random, identity, selected + 1, stats))
                return false;
        }
        if (!feed(state, state.encoded, state.size, random, stats, true, choice == 1))
            return false;
    }
    for (const auto& item : contexts)
    {
        if (item.pending || aether_stream_buffered(&item.parser) != 0)
            return false;
    }
    ++stats.operations;
    return true;
}

bool report(FILE* file, const options& config, const counters& stats, double elapsed,
            const char* stopped_by, bool passed)
{
    const int result = std::fprintf(
        file,
        "{\"schema\":1,\"campaign\":\"persistent_c99_stream\",\"passed\":%s,"
        "\"stopped_by\":\"%s\",\"seed\":%" PRIu64 ",\"requested_seconds\":%" PRIu64 ","
        "\"elapsed_seconds\":%.6f,\"duration_met\":%s,\"operation_limit\":%" PRIu64 ","
        "\"operations\":%" PRIu64 ",\"frames_prepared\":%" PRIu64 ","
        "\"frames_accepted\":%" PRIu64 ",\"frames_abandoned_before_acceptance\":%" PRIu64 ","
        "\"malformed_frames\":%" PRIu64 ",\"parser_rejections\":%" PRIu64 ","
        "\"interruption_resets\":%" PRIu64 ",\"backpressure_checks\":%" PRIu64 ","
        "\"bytes_offered\":%" PRIu64 ",\"bytes_consumed\":%" PRIu64 ","
        "\"discarded_partial_bytes\":%" PRIu64 ",\"integrity_failures\":%" PRIu64 ","
        "\"persistent_contexts\":2,\"context_reconstructions\":0,\"context_storage_bytes\":%zu,"
        "\"rss_initial_kib\":%" PRIu64 ",\"rss_final_kib\":%" PRIu64 ","
        "\"rss_min_kib\":%" PRIu64 ",\"rss_max_kib\":%" PRIu64 ","
        "\"allocation_instrumentation\":false}\n",
        passed ? "true" : "false", stopped_by, config.seed, config.seconds, elapsed,
        elapsed >= static_cast<double>(config.seconds) ? "true" : "false", config.operations,
        stats.operations, stats.prepared, stats.accepted, stats.abandoned, stats.malformed,
        stats.rejected, stats.interruptions, stats.backpressure, stats.offered_bytes,
        stats.consumed_bytes, stats.discarded_partial_bytes, stats.integrity_failures,
        sizeof(std::array<context, 2>), stats.rss_initial, stats.rss_final, stats.rss_min,
        stats.rss_max);
    return result >= 0 && std::fflush(file) == 0;
}
} // namespace

int main(int argc, char** argv)
{
    options config;
    if (!parse(argc, argv, config))
    {
        std::fprintf(stderr,
                     "usage: %s [--seconds 1..604800] [--seed nonzero] [--operations limit] "
                     "[--report path]\n",
                     argv[0]);
        return 2;
    }
    std::array<context, 2> contexts{};
    for (auto& state : contexts)
    {
        if (aether_stream_init(&state.parser, state.storage, sizeof(state.storage),
                               k_payload_limit) != AETHER_STREAM_PROGRESS)
        {
            return 3;
        }
    }
    std::uint8_t corrupt[k_frame_capacity]{};
    constexpr std::uint8_t bad_payload[]{128, 129, 130, 131};
    const auto bad_frame =
        aether_wire_encode({AETHER_WIRE_MESSAGE, 1, 1, 1}, bad_payload, sizeof(bad_payload),
                           corrupt, sizeof(corrupt), k_payload_limit);
    if (bad_frame.status != AETHER_WIRE_OK)
        return 3;
    corrupt[bad_frame.size - 1] ^= 1;
    const long page = ::sysconf(_SC_PAGESIZE);
    if (page <= 0)
        return 3;
    counters stats;
    std::printf("starting persistent C99 stream campaign seed=%" PRIu64 " seconds=%" PRIu64 "\n",
                config.seed, config.seconds);
    std::fflush(stdout);
    if (!rss_kib(stats.rss_initial, static_cast<std::uint64_t>(page)))
        return 3;
    stats.rss_final = stats.rss_initial;
    stats.rss_min = stats.rss_initial;
    stats.rss_max = stats.rss_initial;
    std::uint64_t random = config.seed;
    const auto started = monotonic_clock::now();
    const auto deadline = started + std::chrono::seconds(static_cast<std::int64_t>(config.seconds));
    auto next_sample = started + std::chrono::seconds(1);
    auto next_checkpoint = started + std::chrono::seconds(60);
    const char* stopped_by = "duration";
    bool passed = true;
    while (true)
    {
        const auto now = monotonic_clock::now();
        if (now >= deadline)
            break;
        if (config.operations != 0 && stats.operations >= config.operations)
        {
            stopped_by = "operation_limit";
            break;
        }
        if (!operation(contexts, random, stats, corrupt, bad_frame.size))
        {
            ++stats.integrity_failures;
            passed = false;
            stopped_by = "integrity_failure";
            break;
        }
        if (now >= next_sample)
        {
            if (!sample_memory(stats, static_cast<std::uint64_t>(page)))
            {
                passed = false;
                stopped_by = "memory_probe_failure";
                break;
            }
            next_sample = now + std::chrono::seconds(1);
        }
        if (now >= next_checkpoint)
        {
            std::printf("checkpoint operations=%" PRIu64 " accepted=%" PRIu64 " rejected=%" PRIu64
                        " rss_kib=%" PRIu64 "\n",
                        stats.operations, stats.accepted, stats.rejected, stats.rss_final);
            std::fflush(stdout);
            next_checkpoint = now + std::chrono::seconds(60);
        }
    }
    if (stats.prepared != stats.accepted + stats.abandoned || stats.malformed != stats.rejected ||
        stats.offered_bytes != stats.consumed_bytes + stats.backpressure)
    {
        ++stats.integrity_failures;
        passed = false;
        stopped_by = "accounting_failure";
    }
    if (!sample_memory(stats, static_cast<std::uint64_t>(page)))
    {
        passed = false;
        stopped_by = "memory_probe_failure";
    }
    const double elapsed = std::chrono::duration<double>(monotonic_clock::now() - started).count();
    if (!report(stdout, config, stats, elapsed, stopped_by, passed))
        return 4;
    if (config.report != nullptr)
    {
        FILE* file = std::fopen(config.report, "w");
        if (file == nullptr)
            return 4;
        const bool written = report(file, config, stats, elapsed, stopped_by, passed);
        const int closed = std::fclose(file);
        if (!written || closed != 0)
            return 4;
    }
    return passed ? 0 : 1;
}

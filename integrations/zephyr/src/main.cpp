// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#include "aether/core/endpoints.hpp"
#include "aether/core/pubsub.hpp"
#include "aether/core/rpc.hpp"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

namespace
{
using namespace aether::core;
constexpr std::uint32_t k_iterations = 64;
struct k_thread server_thread;
K_THREAD_STACK_DEFINE(server_stack, 4096);
K_MUTEX_DEFINE(context_mutex);
K_SEM_DEFINE(server_ready, 0, 1);
K_SEM_DEFINE(client_ready, 0, 1);
K_SEM_DEFINE(timeout_ready, 0, 1);
struct k_timer timeout_timer;
[[noreturn]] void finish(int code) noexcept
{
    std::uint32_t block[]{0x20026U, static_cast<std::uint32_t>(code)};
    register std::uint32_t operation asm("r0") = 0x20U;
    register std::uint32_t* argument asm("r1") = block;
    asm volatile("bkpt 0xab" : : "r"(operation), "r"(argument) : "memory");
    while (true)
    {
    }
}
void console_u32(const char* label, std::uint32_t value)
{
    printk("%s%u\n", label, value);
}
void console_puts(const char* text)
{
    printk("%s", text);
}

void check(bool condition, std::uint32_t line)
{
    if (!condition)
    {
        console_u32("AETHER ZEPHYR failure line=", line);
        finish(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

void timeout_callback(struct k_timer*)
{
    CHECK(k_is_in_isr());
    k_sem_give(&timeout_ready);
}

class critical_section
{
public:
    critical_section()
    {
        CHECK(k_mutex_lock(&context_mutex, K_FOREVER) == 0);
    }
    ~critical_section()
    {
        CHECK(k_mutex_unlock(&context_mutex) == 0);
    }
    critical_section(const critical_section&) = delete;
    critical_section& operator=(const critical_section&) = delete;
};

endpoint_status authorize_endpoint(void*, std::uint64_t caller, std::uint64_t owner,
                                   endpoint_operation) noexcept
{
    return caller >= 1 && caller <= 2 && owner >= 1 && owner <= 2
               ? endpoint_status::ok
               : endpoint_status::permission_denied;
}
std::uint32_t native_notifications[2]{};
endpoint_status native_notify(void*, endpoint_handle endpoint) noexcept
{
    ++native_notifications[endpoint.index];
    struct k_sem* target = endpoint.index == 0 ? &server_ready : &client_ready;
    k_sem_give(target);
    return endpoint_status::ok;
}
message_slot request_storage[1];
message_slot response_storage[1];
channel requests(request_storage);
channel responses(response_storage);
pending_request pending[2];
rpc_tracker rpc(requests, pending);
endpoint_entry endpoint_storage[2];
endpoint_registry endpoints(endpoint_storage, {nullptr, authorize_endpoint, native_notify});
endpoint_handle server_endpoint;
endpoint_handle client_endpoint;

std::uint32_t reclaimed{};
std::uint8_t payloads[2][4]{};
ownership_status authorize_buffer(void*, std::uint64_t caller, std::uint64_t owner,
                                  std::uint64_t borrower, buffer_descriptor descriptor,
                                  ownership_operation) noexcept
{
    if (owner != 1 || descriptor.index >= 2 || descriptor.offset != 0 || descriptor.length != 4)
    {
        return ownership_status::permission_denied;
    }
    return caller == 1 || (caller == borrower && caller >= 2 && caller <= 3)
               ? ownership_status::ok
               : ownership_status::permission_denied;
}
ownership_status reclaim_buffer(void*, buffer_descriptor descriptor) noexcept
{
    if (descriptor.index >= 2 || descriptor.length != 4)
    {
        return ownership_status::reclaim_failed;
    }
    ++reclaimed;
    return ownership_status::ok;
}
resource_entry resources[2];
lease_entry leases[3];
ownership_ledger ledger(resources, leases, {nullptr, authorize_buffer, reclaim_buffer});
message_slot fast_storage[1];
message_slot slow_storage[1];
channel fast_queue(fast_storage);
channel slow_queue(slow_storage);
subscription_entry subscriptions[2];
publisher publications(ledger, subscriptions);
subscription_handle fast_subscription;
subscription_handle slow_subscription;
std::uint32_t delivered{};
std::uint32_t slow_rejected{};

void server_task(void*, void*, void*)
{
    for (std::uint32_t iteration = 0; iteration < k_iterations; ++iteration)
    {
        CHECK(k_sem_take(&server_ready, K_SECONDS(5)) == 0);
        critical_section guard;
        CHECK(endpoints.acknowledge(2, server_endpoint) == endpoint_status::ok);
        std::uint8_t request_bytes[64];
        const auto received = requests.receive(1, request_bytes);
        CHECK(received.status == error::ok && received.contract_id == 7);
        const auto request = decode_request({request_bytes, received.size});
        CHECK(request.status == rpc_status::ok && request.payload.size() == 1);
        CHECK(request.payload[0] == iteration);
        const auto delivery = publications.receive(fast_subscription);
        CHECK(delivery.status == publication_status::ok);
        CHECK(delivery.descriptor.index < 2 && delivery.descriptor.length == 4);
        for (unsigned i = 0; i < 4; ++i)
        {
            CHECK(payloads[delivery.descriptor.index][i] ==
                  static_cast<std::uint8_t>(iteration + i));
        }
        CHECK(ledger.release_lease(2, delivery.lease) == ownership_status::ok);
        ++delivered;
        CHECK(send_response(responses, 1, 7, request.key, 0, request.payload) == error::ok);
        CHECK(endpoints.notify(2, client_endpoint) == endpoint_status::ok);
    }
}

void client_task()
{
    {
        critical_section guard;
        CHECK(endpoints.register_endpoint(99, 2).status == endpoint_status::permission_denied);
        const auto server = endpoints.register_endpoint(1, 2);
        const auto client = endpoints.register_endpoint(1, 1);
        CHECK(server.status == endpoint_status::ok && client.status == endpoint_status::ok);
        server_endpoint = server.handle;
        client_endpoint = client.handle;
        const auto fast = publications.subscribe(9, 2, fast_queue);
        const auto slow = publications.subscribe(9, 3, slow_queue);
        CHECK(fast.status == publication_status::ok && slow.status == publication_status::ok);
        fast_subscription = fast.subscription;
        slow_subscription = slow.subscription;
        const auto cancelled = rpc.submit(7, {});
        CHECK(cancelled.status == rpc_status::ok);
        const auto exhausted = rpc.submit(7, {});
        CHECK(exhausted.status == rpc_status::transport_rejected &&
              exhausted.transport_status == error::full);
        CHECK(rpc.cancel(cancelled.key) == rpc_status::ok);
        CHECK(rpc.take(cancelled.key, {}).state == rpc_state::cancelled);
        std::uint8_t bytes[64];
        CHECK(requests.receive(1, bytes).status == error::ok);
    }
    request_key timed_key;
    {
        critical_section guard;
        const auto timed =
            rpc.submit(7, {}, {true, static_cast<std::uint64_t>(k_uptime_get()) + 2});
        CHECK(timed.status == rpc_status::ok);
        timed_key = timed.key;
    }
    k_timer_start(&timeout_timer, K_MSEC(3), K_NO_WAIT);
    CHECK(k_sem_take(&timeout_ready, K_SECONDS(5)) == 0);
    {
        critical_section guard;
        CHECK(rpc.expire(static_cast<std::uint64_t>(k_uptime_get())) == rpc_status::ok);
        CHECK(rpc.take(timed_key, {}).state == rpc_state::timed_out);
        std::uint8_t bytes[64];
        CHECK(requests.receive(1, bytes).status == error::ok);
    }
    for (std::uint32_t iteration = 0; iteration < k_iterations; ++iteration)
    {
        request_key key;
        {
            critical_section guard;
            const auto resource = ledger.register_resource(1, 1, 4);
            CHECK(resource.status == ownership_status::ok);
            for (unsigned i = 0; i < 4; ++i)
            {
                payloads[resource.descriptor.index][i] = static_cast<std::uint8_t>(iteration + i);
            }
            subscriber_delivery results[2];
            const auto published = publications.publish(1, 9, resource.descriptor, results);
            CHECK(published.status == publication_status::ok);
            CHECK(results[0].status == publication_status::ok);
            if (iteration == 0)
            {
                CHECK(published.delivered == 2 && published.rejected == 0);
            }
            else
            {
                CHECK(published.delivered == 1 && published.rejected == 1);
                CHECK(results[1].queue_status == error::full);
                ++slow_rejected;
            }
            CHECK(ledger.release_producer(1, resource.descriptor) == ownership_status::ok);
            const auto value = static_cast<std::uint8_t>(iteration);
            const auto submitted = rpc.submit(7, {&value, 1});
            CHECK(submitted.status == rpc_status::ok);
            key = submitted.key;
            CHECK(endpoints.notify(1, server_endpoint) == endpoint_status::ok);
            CHECK(endpoints.notify(1, server_endpoint) == endpoint_status::ok);
        }
        CHECK(k_sem_take(&client_ready, K_SECONDS(5)) == 0);
        {
            critical_section guard;
            CHECK(endpoints.acknowledge(1, client_endpoint) == endpoint_status::ok);
            std::uint8_t bytes[64];
            const auto response = responses.receive(1, bytes);
            CHECK(response.status == error::ok && response.contract_id == 7);
            CHECK(rpc.accept_response(7, {bytes, response.size}) == rpc_status::ok);
            std::uint8_t value{};
            const auto completion = rpc.take(key, {&value, 1});
            CHECK(completion.status == rpc_status::ok && completion.state == rpc_state::responded);
            CHECK(value == iteration);
        }
    }
    {
        critical_section guard;
        CHECK(delivered == k_iterations && slow_rejected == k_iterations - 1);
        CHECK(native_notifications[0] == k_iterations && native_notifications[1] == k_iterations);
        publications.shutdown();
        CHECK(publications.unsubscribe(1, fast_subscription).removed);
        const auto cleanup = publications.unsubscribe(1, slow_subscription);
        CHECK(cleanup.removed && cleanup.dequeued == 1 && cleanup.leases_released == 1);
        CHECK(reclaimed == k_iterations);
        const auto counts = ledger.counts();
        CHECK(counts.resources == 0 && counts.leases == 0 && counts.producers == 0);
        rpc.shutdown();
        CHECK(requests.close(1) == error::ok && responses.close(1) == error::ok);
        CHECK(requests.pending() == 0 && responses.pending() == 0);
        CHECK(endpoints.unregister_endpoint(1, server_endpoint) == endpoint_status::ok);
        CHECK(endpoints.unregister_endpoint(1, client_endpoint) == endpoint_status::ok);
        CHECK(endpoints.notify(1, server_endpoint) == endpoint_status::stale_handle);
    }
    CHECK(k_thread_join(&server_thread, K_SECONDS(1)) == 0);
    k_timer_stop(&timeout_timer);
    CHECK(k_sem_take(&timeout_ready, K_NO_WAIT) != 0);
    k_sem_reset(&server_ready);
    k_sem_reset(&client_ready);
    k_sem_reset(&timeout_ready);
    console_u32("Native timer completions=", 1);
    console_u32("Native notifications=", native_notifications[0] + native_notifications[1]);
    console_u32("RPC responses=", delivered);
    console_u32("Slow subscriber rejected=", slow_rejected);
    console_u32("Buffers reclaimed=", reclaimed);
    // Query the native kernel's initialized-stack pattern. The server has joined;
    // the client is the current thread. No live stack is repainted by this fixture.
    std::size_t client_unused{}, server_unused{};
    CHECK(k_thread_stack_space_get(k_current_get(), &client_unused) == 0);
    CHECK(k_thread_stack_space_get(&server_thread, &server_unused) == 0);
    const auto client_bytes = k_current_get()->stack_info.size;
    const auto server_bytes = server_thread.stack_info.size;
    CHECK(client_unused > 64 && client_unused <= client_bytes);
    CHECK(server_unused > 64 && server_unused <= server_bytes);
    console_u32("Client thread writable stack bytes=", static_cast<std::uint32_t>(client_bytes));
    console_u32("Client thread observed used bytes=",
                static_cast<std::uint32_t>(client_bytes - client_unused));
    console_u32("Server thread writable stack bytes=", static_cast<std::uint32_t>(server_bytes));
    console_u32("Server thread observed used bytes=",
                static_cast<std::uint32_t>(server_bytes - server_unused));
    console_puts("AETHER ZEPHYR RUNTIME PASS\n");
    finish(0);
}
} // namespace

int main()
{
    k_timer_init(&timeout_timer, timeout_callback, nullptr);
    k_thread_priority_set(k_current_get(), 3);
    CHECK(k_thread_create(&server_thread, server_stack, K_THREAD_STACK_SIZEOF(server_stack),
                          server_task, nullptr, nullptr, nullptr, 5, 0, K_NO_WAIT) != nullptr);
    client_task();
    return 40;
}

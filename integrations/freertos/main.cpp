// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#include "aether/core/endpoints.hpp"
#include "aether/core/pubsub.hpp"
#include "aether/core/rpc.hpp"
#include "board.hpp"

extern "C"
{
#include "FreeRTOS.h"
#include "task.h"
}

namespace
{
using namespace aether::core;
constexpr std::uint32_t k_iterations = 64;
TaskHandle_t client_task_handle{};
TaskHandle_t server_task_handle{};
StaticTask_t client_task_storage;
StaticTask_t server_task_storage;
StackType_t client_stack[1536];
StackType_t server_stack[1536];

void check(bool condition, std::uint32_t line)
{
    if (!condition)
    {
        console_u32("AETHER FREERTOS failure line=", line);
        board_exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

class critical_section
{
public:
    critical_section()
    {
        taskENTER_CRITICAL();
    }
    ~critical_section()
    {
        taskEXIT_CRITICAL();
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
    TaskHandle_t target = endpoint.index == 0 ? server_task_handle : client_task_handle;
    return xTaskNotifyGive(target) == pdPASS ? endpoint_status::ok
                                             : endpoint_status::notification_failed;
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

void server_task(void*)
{
    for (std::uint32_t iteration = 0; iteration < k_iterations; ++iteration)
    {
        CHECK(ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000)) != 0);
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
    vTaskSuspend(nullptr);
    board_exit(2);
}

void client_task(void*)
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
            rpc.submit(7, {}, {true, static_cast<std::uint64_t>(xTaskGetTickCount()) + 2});
        CHECK(timed.status == rpc_status::ok);
        timed_key = timed.key;
    }
    vTaskDelay(3);
    {
        critical_section guard;
        CHECK(rpc.expire(xTaskGetTickCount()) == rpc_status::ok);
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
        CHECK(ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000)) != 0);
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
    console_u32("Native notifications=", native_notifications[0] + native_notifications[1]);
    console_u32("RPC responses=", delivered);
    console_u32("Slow subscriber rejected=", slow_rejected);
    console_u32("Buffers reclaimed=", reclaimed);
    // Native kernel fill-pattern observation, sampled before final reporting.
    // This is not the separate exception/interrupt MSP stack or a worst-case bound.
    const auto client_free = uxTaskGetStackHighWaterMark(client_task_handle);
    const auto server_free = uxTaskGetStackHighWaterMark(server_task_handle);
    CHECK(client_free > 32 && client_free <= 1536);
    CHECK(server_free > 32 && server_free <= 1536);
    console_u32("Task stack reserved bytes each=", 1536U * sizeof(StackType_t));
    console_u32("Client task observed used bytes=",
                static_cast<std::uint32_t>((1536U - client_free) * sizeof(StackType_t)));
    console_u32("Server task observed used bytes=",
                static_cast<std::uint32_t>((1536U - server_free) * sizeof(StackType_t)));
    console_puts("AETHER FREERTOS RUNTIME PASS\n");
    board_exit(0);
}
} // namespace

extern "C" void vApplicationGetIdleTaskMemory(StaticTask_t** task, StackType_t** stack,
                                              configSTACK_DEPTH_TYPE* depth)
{
    static StaticTask_t idle_task;
    static StackType_t idle_stack[configMINIMAL_STACK_SIZE];
    *task = &idle_task;
    *stack = idle_stack;
    *depth = configMINIMAL_STACK_SIZE;
}
extern "C" void vApplicationStackOverflowHook(TaskHandle_t, char*)
{
    board_exit(30);
}
int main()
{
    board_init();
    client_task_handle = xTaskCreateStatic(client_task, "client", 1536, nullptr, 3, client_stack,
                                           &client_task_storage);
    server_task_handle = xTaskCreateStatic(server_task, "server", 1536, nullptr, 2, server_stack,
                                           &server_task_storage);
    CHECK(client_task_handle != nullptr && server_task_handle != nullptr);
    vTaskStartScheduler();
    return 40;
}

#include "../common/cpu_sampling.hpp"
// SPDX-License-Identifier: MIT
#include "platform.h"

#include <FreeRTOS.h>

#include <cstdint>
#include <semphr.h>
#include <task.h>
#include <timers.h>
namespace
{
StaticTask_t task_storage[2], idle_storage, timer_task_storage;
StackType_t stacks[2][2048], idle_stack[256], timer_stack[512];
TaskHandle_t tasks[2];
StaticSemaphore_t mutex_storage;
SemaphoreHandle_t mutex;
StaticTimer_t timer_storage;
StaticQueue_t benchmark_queue_storage;
std::uint8_t benchmark_bytes[32];
QueueHandle_t benchmark_queue;
StaticSemaphore_t benchmark_signal_storage;
SemaphoreHandle_t benchmark_signal;
volatile std::uint32_t timer_events = 0, irq_events = 0, isr_notifications = 0;
void producer(void*)
{
    aether_h743_producer();
    h743_finish(210);
}
void consumer(void*)
{
    aether_h743_consumer();
    vTaskSuspend(nullptr);
    for (;;)
        vTaskDelay(portMAX_DELAY);
}
void timer(TimerHandle_t)
{
    timer_events = timer_events + 1;
    h743_notify(0);
}
} // namespace
extern "C" void h743_lock()
{
    if (xSemaphoreTake(mutex, portMAX_DELAY) != pdTRUE)
        h743_finish(202);
}
extern "C" void h743_unlock()
{
    if (xSemaphoreGive(mutex) != pdTRUE)
        h743_finish(203);
}
extern "C" void h743_notify(unsigned role)
{
    if (role > 1 || xTaskNotify(tasks[role], 1, eSetBits) != pdPASS)
        h743_finish(204);
}
extern "C" void h743_wait(unsigned role, std::uint32_t ticks)
{
    if (role > 1 || xTaskGetCurrentTaskHandle() != tasks[role])
        h743_finish(205);
    std::uint32_t value;
    (void)xTaskNotifyWait(0, 1, &value, ticks);
}
extern "C" std::uint64_t h743_ticks()
{
    return xTaskGetTickCount();
}
extern "C" std::uint32_t h743_timer_events()
{
    return timer_events;
}
extern "C" std::uint32_t h743_irq_events()
{
    return irq_events;
}
extern "C" std::uint32_t h743_stack_unused(unsigned role)
{
    return role < 2 ? uxTaskGetStackHighWaterMark(tasks[role]) * sizeof(StackType_t) : 0;
}
extern "C" std::uint32_t h743_stack_capacity(unsigned role)
{
    return role < 2 ? sizeof(stacks[role]) : 0;
}
extern "C" void vApplicationTickHook()
{
    h743_record_cpu_sample(xTaskGetCurrentTaskHandle() == xTaskGetIdleTaskHandle());
    irq_events = irq_events + 1;
    if ((irq_events % 10) == 0)
    {
        BaseType_t higher = pdFALSE;
        if (xTaskNotifyFromISR(tasks[1], 1, eSetBits, &higher) != pdPASS)
            h743_finish(212);
        isr_notifications = isr_notifications + 1;
        portYIELD_FROM_ISR(higher);
    }
}
extern "C" void vApplicationStackOverflowHook(TaskHandle_t, char*)
{
    h743_finish(206);
}
extern "C" void vApplicationGetIdleTaskMemory(StaticTask_t** t, StackType_t** s, std::uint32_t* n)
{
    *t = &idle_storage;
    *s = idle_stack;
    *n = 256;
}
extern "C" void vApplicationGetTimerTaskMemory(StaticTask_t** t, StackType_t** s, std::uint32_t* n)
{
    *t = &timer_task_storage;
    *s = timer_stack;
    *n = 512;
}
int main()
{
    benchmark_queue = xQueueCreateStatic(1, 32, benchmark_bytes, &benchmark_queue_storage);
    benchmark_signal = xSemaphoreCreateBinaryStatic(&benchmark_signal_storage);
    if (!benchmark_queue || !benchmark_signal)
        h743_finish(209);
    mutex = xSemaphoreCreateMutexStatic(&mutex_storage);
    tasks[0] =
        xTaskCreateStatic(producer, "producer", 2048, nullptr, 2, stacks[0], &task_storage[0]);
    tasks[1] =
        xTaskCreateStatic(consumer, "consumer", 2048, nullptr, 2, stacks[1], &task_storage[1]);
    const auto handle = xTimerCreateStatic("wake", 10, pdTRUE, nullptr, timer, &timer_storage);
    if (!mutex || !tasks[0] || !tasks[1] || !handle || xTimerStart(handle, 0) != pdPASS)
        h743_finish(207);
    vTaskStartScheduler();
    h743_finish(208);
}

extern "C" int h743_native_queue_roundtrip(const std::uint8_t* input, std::uint8_t* output)
{
    return (xQueueSend(benchmark_queue, input, 0) == pdPASS &&
            xQueueReceive(benchmark_queue, output, 0) == pdPASS)
               ? 0
               : -1;
}
extern "C" int h743_native_notify_roundtrip()
{
    return (xSemaphoreGive(benchmark_signal) == pdTRUE &&
            xSemaphoreTake(benchmark_signal, 0) == pdTRUE)
               ? 0
               : -1;
}

extern "C" std::uint32_t h743_isr_notifications()
{
    return isr_notifications;
}

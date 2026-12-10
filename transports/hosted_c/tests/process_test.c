/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE 1
#include "aether/hosted.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define RPC_CONTRACT UINT32_C(0xf0000001)
#define NOTIFICATION_CONTRACT UINT32_C(0xe0000002)
#define GENERATION UINT64_C(77)
#define TIMEOUT_NS UINT64_C(5000000000)
static pid_t child_pid = -1;
static void check(int condition, int line)
{
    if (!condition)
    {
        fprintf(stderr, "hosted C failure line=%d pid=%ld errno=%d\n", line, (long)getpid(), errno);
        if (child_pid > 0)
        {
            kill(child_pid, SIGKILL);
            waitpid(child_pid, NULL, 0);
        }
        exit(1);
    }
}
#define CHECK(value) check((value), __LINE__)
static uint64_t now_ns(void)
{
    struct timespec time;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &time) == 0);
    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}
static void pause_fd(int descriptor, uint64_t deadline)
{
    struct pollfd event = {descriptor, POLLIN, 0};
    CHECK(now_ns() < deadline);
    CHECK(poll(&event, 1, 1) >= 0 || errno == EINTR);
}
static void wait_connection(aether_host_connection *connection, uint64_t deadline)
{
    aether_host_native_view view = aether_host_connection_view(connection);
    struct pollfd events[2] = {{view.control_handle, view.control_events, 0},
                               {view.wake_handle, POLLIN, 0}};
    CHECK(now_ns() < deadline);
    CHECK(poll(events, 2, 1) >= 0 || errno == EINTR);
}
static void *aligned_storage(uint8_t *storage, size_t capacity, aether_host_requirement needed)
{
    uintptr_t start = (uintptr_t)storage;
    size_t skip;
    CHECK(needed.status == AETHER_HOST_OK && needed.alignment != 0);
    skip = (needed.alignment - start % needed.alignment) % needed.alignment;
    CHECK(skip <= capacity && needed.size <= capacity - skip);
    return storage + skip;
}
static int authorize(void *context, aether_host_peer peer)
{
    unsigned *calls = (unsigned *)context;
    ++*calls;
    return peer.uid == (uint32_t)geteuid() && peer.pid > 0;
}
static void send_signal(int fd, char signal)
{
    CHECK(write(fd, &signal, 1) == 1);
}
static void receive_signal(int fd, char expected, uint64_t deadline)
{
    char value = 0;
    for (;;)
    {
        ssize_t count = read(fd, &value, 1);
        if (count == 1)
        {
            CHECK(value == expected);
            return;
        }
        CHECK(count < 0 && (errno == EAGAIN || errno == EINTR));
        pause_fd(fd, deadline);
    }
}
static aether_host_receive_result receive_message(aether_host_connection *connection,
                                                  uint8_t *bytes, size_t capacity,
                                                  uint64_t deadline)
{
    for (;;)
    {
        aether_host_status wake = aether_host_consume_wake(connection);
        aether_host_receive_result received;
        CHECK(wake == AETHER_HOST_OK || wake == AETHER_HOST_PENDING);
        received = aether_host_receive(connection, bytes, capacity);
        if (received.status != AETHER_HOST_EMPTY)
            return received;
        wait_connection(connection, deadline);
    }
}
static uint64_t get64(const uint8_t *bytes)
{
    uint64_t value = 0;
    unsigned index;
    for (index = 0; index < 8; ++index)
        value |= (uint64_t)bytes[index] << (index * 8);
    return value;
}
static uint32_t get32(const uint8_t *bytes)
{
    uint32_t value = 0;
    unsigned index;
    for (index = 0; index < 4; ++index)
        value |= (uint32_t)bytes[index] << (index * 8);
    return value;
}
static int client(const char *name, int commands, int reports)
{
    uint8_t connection_bytes[4096], rpc_bytes[16384], extra_bytes[16384];
    aether_host_connection *connection = NULL;
    aether_host_rpc *rpc = NULL;
    aether_host_rpc *extra = NULL;
    aether_host_requirement connection_size = aether_host_connection_requirement();
    aether_host_requirement rpc_size = aether_host_rpc_requirement(4);
    void *connection_storage =
        aligned_storage(connection_bytes, sizeof(connection_bytes), connection_size);
    void *rpc_storage = aligned_storage(rpc_bytes, sizeof(rpc_bytes), rpc_size);
    void *extra_storage = aligned_storage(extra_bytes, sizeof(extra_bytes), rpc_size);
    uint64_t deadline = now_ns() + TIMEOUT_NS;
    unsigned policy_calls = 0, index, replies = 0, notifications = 0;
    aether_host_policy policy = {&policy_calls, authorize};
    aether_host_key keys[4];
    uint8_t notification[64];
    aether_host_send_result sent;
    alarm(20);
    CHECK(aether_host_rpc_requirement(0).status == AETHER_HOST_INVALID_ARGUMENT);
    CHECK(aether_host_rpc_requirement(SIZE_MAX).status == AETHER_HOST_INVALID_ARGUMENT);
    CHECK(aether_host_connection_init(connection_storage, connection_size.size - 1, &connection) ==
              AETHER_HOST_INSUFFICIENT_STORAGE &&
          connection == NULL);
    CHECK(aether_host_connection_init((uint8_t *)connection_storage + 1, connection_size.size,
                                      &connection) == AETHER_HOST_INVALID_ARGUMENT &&
          connection == NULL);
    CHECK(aether_host_connection_init(connection_storage, connection_size.size, &connection) ==
          AETHER_HOST_OK);
    CHECK(aether_host_rpc_init(rpc_storage, rpc_size.size, connection, 4, 1, &rpc) ==
              AETHER_HOST_INVALID_STATE &&
          rpc == NULL);
    CHECK(aether_host_connect(connection, name, strlen(name), 8, policy, deadline) ==
          AETHER_HOST_PENDING);
    while (aether_host_connection_view(connection).state != AETHER_HOST_READY)
    {
        aether_host_status status = aether_host_progress(connection, now_ns());
        CHECK(status == AETHER_HOST_PENDING || status == AETHER_HOST_OK);
        wait_connection(connection, deadline);
    }
    CHECK(policy_calls == 1 && aether_host_connection_view(connection).generation == GENERATION);
    for (index = 0; index < 64; ++index)
        notification[index] = (uint8_t)index;
    sent = aether_host_send(connection, GENERATION + 1, NOTIFICATION_CONTRACT, notification,
                            sizeof(notification));
    CHECK(!sent.attempted && sent.error == AETHER_HOST_ERROR_STALE_GENERATION);
    sent = aether_host_send(connection, GENERATION, NOTIFICATION_CONTRACT, NULL, 1);
    CHECK(!sent.attempted && sent.error == AETHER_HOST_ERROR_INVALID_ARGUMENT);
    for (index = 0; index < 8; ++index)
    {
        sent = aether_host_send(connection, GENERATION, NOTIFICATION_CONTRACT, notification,
                                sizeof(notification));
        CHECK(sent.attempted && sent.error == AETHER_HOST_ERROR_OK &&
              sent.publication == AETHER_HOST_PUBLISHED && sent.notification == AETHER_HOST_OK);
    }
    sent = aether_host_send(connection, GENERATION, NOTIFICATION_CONTRACT, notification,
                            sizeof(notification));
    CHECK(sent.attempted && sent.error == AETHER_HOST_ERROR_FULL &&
          sent.publication == AETHER_HOST_FULL);
    send_signal(reports, 'f');
    receive_signal(commands, 'g', deadline);
    CHECK(aether_host_rpc_init(rpc_storage, rpc_size.size, connection, 4, 1, &rpc) ==
          AETHER_HOST_OK);
    CHECK(aether_host_rpc_init(extra_storage, rpc_size.size, connection, 4, 1, &extra) ==
              AETHER_HOST_BUSY &&
          extra == NULL);
    CHECK(aether_host_connection_close(connection) == AETHER_HOST_BUSY);
    CHECK(aether_host_connection_destroy(&connection) == AETHER_HOST_BUSY && connection != NULL);
    for (index = 0; index < 4; ++index)
    {
        uint8_t value = (uint8_t)index;
        aether_host_submission submitted =
            aether_host_rpc_submit(rpc, RPC_CONTRACT, &value, 1, index == 1, 100);
        CHECK(submitted.status == AETHER_HOST_RPC_OK && submitted.send.attempted &&
              submitted.send.publication == AETHER_HOST_PUBLISHED);
        CHECK(submitted.key.generation == GENERATION && submitted.key.id == index + 1);
        keys[index] = submitted.key;
    }
    {
        aether_host_submission full = aether_host_rpc_submit(rpc, RPC_CONTRACT, NULL, 0, 0, 0);
        CHECK(full.status == AETHER_HOST_RPC_FULL && !full.send.attempted);
    }
    CHECK(aether_host_rpc_outstanding(rpc) == 4 &&
          aether_host_rpc_destroy(&rpc) == AETHER_HOST_BUSY);
    CHECK(aether_host_rpc_cancel(rpc, keys[0]) == AETHER_HOST_RPC_OK);
    CHECK(aether_host_rpc_expire(rpc, 100) == AETHER_HOST_RPC_OK);
    CHECK(aether_host_rpc_expire(rpc, 99) == AETHER_HOST_RPC_CLOCK_REGRESSED);
    while (replies < 4 || notifications < 1)
    {
        uint8_t frame[64];
        aether_host_receive_result received =
            receive_message(connection, frame, sizeof(frame), deadline);
        CHECK(received.status == AETHER_HOST_PUBLISHED);
        CHECK(aether_host_notify_peer(connection) == AETHER_HOST_OK);
        if (received.contract_id == NOTIFICATION_CONTRACT)
        {
            CHECK(received.size == 64 && memcmp(frame, notification, 64) == 0);
            ++notifications;
        }
        else
        {
            aether_host_rpc_status status;
            index = 3 - replies;
            CHECK(received.contract_id == RPC_CONTRACT && received.size == 21);
            CHECK(get64(frame) == GENERATION && get64(frame + 8) == keys[index].id);
            if (index == 2)
            {
                aether_host_key decoded_key = {get64(frame), get64(frame + 8)};
                status = aether_host_rpc_accept_decoded(rpc, decoded_key, received.contract_id,
                                                        get32(frame + 16), frame + 20,
                                                        received.size - 20);
            }
            else
                status = aether_host_rpc_accept(rpc, received.contract_id, frame, received.size);
            CHECK(status == (index < 2 ? AETHER_HOST_RPC_LATE_RESPONSE : AETHER_HOST_RPC_OK));
            ++replies;
        }
    }
    for (index = 0; index < 4; ++index)
    {
        uint8_t output = 0;
        aether_host_completion completion;
        if (index >= 2)
        {
            completion = aether_host_rpc_collect(rpc, keys[index], NULL, 0);
            CHECK(completion.status == AETHER_HOST_RPC_INSUFFICIENT_CAPACITY &&
                  aether_host_rpc_outstanding(rpc) == 4 - index);
        }
        completion = aether_host_rpc_collect(rpc, keys[index], &output, 1);
        CHECK(completion.status == AETHER_HOST_RPC_OK);
        if (index == 0)
            CHECK(completion.state == AETHER_HOST_RPC_CANCELLED && completion.size == 0);
        else if (index == 1)
            CHECK(completion.state == AETHER_HOST_RPC_TIMED_OUT && completion.size == 0);
        else
            CHECK(completion.state == AETHER_HOST_RPC_RESPONDED &&
                  completion.remote_status == 40 + index && completion.size == 1 &&
                  output == index);
        CHECK(aether_host_rpc_poll(rpc, keys[index]).status == AETHER_HOST_RPC_UNKNOWN_REQUEST);
    }
    CHECK(aether_host_rpc_shutdown(rpc) == AETHER_HOST_RPC_OK);
    CHECK(aether_host_rpc_submit(rpc, RPC_CONTRACT, NULL, 0, 0, 0).status ==
          AETHER_HOST_RPC_STOPPED);
    CHECK(aether_host_rpc_destroy(&rpc) == AETHER_HOST_OK && rpc == NULL);
    CHECK(aether_host_rpc_destroy(&rpc) == AETHER_HOST_OK);
    CHECK(aether_host_rpc_init(rpc_storage, rpc_size.size, connection, 4, 1, &rpc) ==
              AETHER_HOST_INVALID_ARGUMENT &&
          rpc == NULL);
    /* New tracker restores a fresh correlation counter in the same native session. */
    CHECK(aether_host_rpc_init(rpc_storage, rpc_size.size, connection, 4, 5, &rpc) ==
          AETHER_HOST_OK);
    {
        aether_host_submission submitted = aether_host_rpc_submit(rpc, RPC_CONTRACT, NULL, 0, 0, 0);
        CHECK(submitted.status == AETHER_HOST_RPC_OK && submitted.key.id == 5);
        CHECK(aether_host_rpc_transport_failed(rpc) == AETHER_HOST_RPC_OK);
        CHECK(aether_host_rpc_collect(rpc, submitted.key, NULL, 0).state ==
              AETHER_HOST_RPC_TRANSPORT_FAILURE);
    }
    CHECK(aether_host_rpc_destroy(&rpc) == AETHER_HOST_OK);
    receive_signal(commands, 'z', deadline);
    CHECK(aether_host_shutdown_send(connection).publication == AETHER_HOST_PUBLISHED);
    CHECK(receive_message(connection, NULL, 0, deadline).status == AETHER_HOST_CLOSED);
    CHECK(aether_host_connection_close(connection) == AETHER_HOST_OK);
    CHECK(aether_host_connection_destroy(&connection) == AETHER_HOST_OK && connection == NULL);
    CHECK(aether_host_connection_destroy(&connection) == AETHER_HOST_OK);
    close(commands);
    close(reports);
    return 0;
}
static void server(const char *executable)
{
    uint8_t listener_bytes[4096], connection_bytes[4096];
    aether_host_listener *listener = NULL;
    aether_host_connection *connection = NULL;
    aether_host_requirement listener_size = aether_host_listener_requirement();
    aether_host_requirement connection_size = aether_host_connection_requirement();
    unsigned policy_calls = 0, index;
    aether_host_policy policy = {&policy_calls, authorize};
    char name[80];
    int commands[2], reports[2];
    uint64_t deadline = now_ns() + TIMEOUT_NS;
    aether_host_key keys[4];
    uint8_t payloads[4], notification[64];
    snprintf(name, sizeof(name), "aether-host-c-%ld", (long)getpid());
    CHECK(aether_host_listener_init(
              aligned_storage(listener_bytes, sizeof(listener_bytes), listener_size),
              listener_size.size, &listener) == AETHER_HOST_OK);
    CHECK(aether_host_connection_init(
              aligned_storage(connection_bytes, sizeof(connection_bytes), connection_size),
              connection_size.size, &connection) == AETHER_HOST_OK);
    CHECK(aether_host_listener_open(listener, name, strlen(name)) == AETHER_HOST_OK);
    CHECK(aether_host_listener_handle(listener) >= 0);
    CHECK(pipe2(commands, O_NONBLOCK | O_CLOEXEC) == 0 &&
          pipe2(reports, O_NONBLOCK | O_CLOEXEC) == 0);
    child_pid = fork();
    CHECK(child_pid >= 0);
    if (child_pid == 0)
    {
        char input[24], output[24];
        child_pid = -1;
        close(commands[1]);
        close(reports[0]);
        CHECK(fcntl(commands[0], F_SETFD, 0) == 0 && fcntl(reports[1], F_SETFD, 0) == 0);
        snprintf(input, sizeof(input), "%d", commands[0]);
        snprintf(output, sizeof(output), "%d", reports[1]);
        execl(executable, executable, "--client", name, input, output, (char *)NULL);
        _exit(127);
    }
    close(commands[0]);
    close(reports[1]);
    while (aether_host_connection_view(connection).state != AETHER_HOST_READY)
    {
        aether_host_native_view view = aether_host_connection_view(connection);
        aether_host_status status;
        if (view.state == AETHER_HOST_CONNECTION_CLOSED)
            status =
                aether_host_listener_accept(listener, connection, 8, GENERATION, policy, deadline);
        else
            status = aether_host_progress(connection, now_ns());
        CHECK(status == AETHER_HOST_PENDING || status == AETHER_HOST_OK);
        pause_fd(aether_host_listener_handle(listener), deadline);
    }
    CHECK(policy_calls == 1 && aether_host_connection_view(connection).peer.pid == child_pid);
    receive_signal(reports[0], 'f', deadline);
    for (index = 0; index < 8; ++index)
    {
        unsigned byte;
        aether_host_receive_result received =
            receive_message(connection, notification, sizeof(notification), deadline);
        CHECK(received.status == AETHER_HOST_PUBLISHED &&
              received.contract_id == NOTIFICATION_CONTRACT && received.size == 64);
        for (byte = 0; byte < 64; ++byte)
            CHECK(notification[byte] == byte);
    }
    CHECK(aether_host_notify_peer(connection) == AETHER_HOST_OK);
    send_signal(commands[1], 'g');
    for (index = 0; index < 4; ++index)
    {
        uint8_t frame[64];
        aether_host_receive_result received =
            receive_message(connection, frame, sizeof(frame), deadline);
        aether_host_request request = aether_host_decode_request(frame, received.size);
        CHECK(received.status == AETHER_HOST_PUBLISHED && received.contract_id == RPC_CONTRACT);
        CHECK(request.status == AETHER_HOST_RPC_OK && request.key.generation == GENERATION &&
              request.key.id == index + 1 && request.size == 1 && request.payload[0] == index);
        keys[index] = request.key;
        payloads[index] = request.payload[0];
    }
    CHECK(aether_host_send(connection, GENERATION, NOTIFICATION_CONTRACT, notification,
                           sizeof(notification))
              .publication == AETHER_HOST_PUBLISHED);
    for (index = 4; index > 0; --index)
    {
        aether_host_send_result sent =
            aether_host_respond(connection, GENERATION, RPC_CONTRACT, keys[index - 1], 39 + index,
                                &payloads[index - 1], 1);
        CHECK(sent.error == AETHER_HOST_ERROR_OK && sent.attempted &&
              sent.publication == AETHER_HOST_PUBLISHED && sent.notification == AETHER_HOST_OK);
    }
    {
        uint8_t frame[64];
        aether_host_receive_result received =
            receive_message(connection, frame, sizeof(frame), deadline);
        aether_host_request request = aether_host_decode_request(frame, received.size);
        CHECK(received.status == AETHER_HOST_PUBLISHED && request.status == AETHER_HOST_RPC_OK &&
              request.key.id == 5 && request.size == 0);
    }
    CHECK(aether_host_shutdown_send(connection).publication == AETHER_HOST_PUBLISHED);
    send_signal(commands[1], 'z');
    CHECK(receive_message(connection, NULL, 0, deadline).status == AETHER_HOST_CLOSED);
    CHECK(aether_host_connection_destroy(&connection) == AETHER_HOST_OK);
    CHECK(aether_host_listener_close(listener) == AETHER_HOST_OK);
    CHECK(aether_host_listener_destroy(&listener) == AETHER_HOST_OK && listener == NULL);
    {
        int status;
        CHECK(waitpid(child_pid, &status, 0) == child_pid && WIFEXITED(status) &&
              WEXITSTATUS(status) == 0);
        child_pid = -1;
    }
    close(commands[1]);
    close(reports[0]);
    CHECK(aether_host_decode_request(NULL, 1).status == AETHER_HOST_RPC_INVALID_ARGUMENT);
    CHECK(aether_host_connection_view(NULL).control_handle == -1);
    puts("Pure C99 hosted API: real fork/exec, caller storage, raw notifications/full lane, async "
         "reverse RPC, cancel/expire/late/collect/failure and lifecycle passed");
}
int main(int argc, char **argv)
{
    alarm(25);
    if (argc == 5 && strcmp(argv[1], "--client") == 0)
        return client(argv[2], atoi(argv[3]), atoi(argv[4]));
    server("/proc/self/exe");
    return 0;
}

/* SPDX-License-Identifier: MIT */
#ifndef AETHER_HOSTED_H
#define AETHER_HOSTED_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif
#define AETHER_HOST_ABI_VERSION 2u
#define AETHER_HOST_MESSAGE_CAPACITY 64u
#define AETHER_HOST_REQUEST_CAPACITY 48u
#define AETHER_HOST_RESPONSE_CAPACITY 44u
#define AETHER_HOST_PENDING_LIMIT 65536u

    typedef struct aether_host_listener aether_host_listener;
    typedef struct aether_host_connection aether_host_connection;
    typedef struct aether_host_rpc aether_host_rpc;
    typedef enum aether_host_status
    {
        AETHER_HOST_OK,
        AETHER_HOST_PENDING,
        AETHER_HOST_INVALID_ARGUMENT,
        AETHER_HOST_INVALID_STATE,
        AETHER_HOST_PERMISSION_DENIED,
        AETHER_HOST_PROTOCOL_ERROR,
        AETHER_HOST_PEER_CLOSED,
        AETHER_HOST_TIMED_OUT,
        AETHER_HOST_SYSTEM_ERROR,
        AETHER_HOST_BUSY,
        AETHER_HOST_INSUFFICIENT_STORAGE
    } aether_host_status;
    typedef enum aether_host_publication
    {
        AETHER_HOST_PUBLISHED,
        AETHER_HOST_PUB_INVALID_ARGUMENT,
        AETHER_HOST_INVALID_LAYOUT,
        AETHER_HOST_PUB_STALE_GENERATION,
        AETHER_HOST_FULL,
        AETHER_HOST_EMPTY,
        AETHER_HOST_CLOSED,
        AETHER_HOST_INSUFFICIENT_CAPACITY
    } aether_host_publication;
    typedef enum aether_host_error
    {
        AETHER_HOST_ERROR_OK,
        AETHER_HOST_ERROR_INVALID_ARGUMENT,
        AETHER_HOST_ERROR_FULL,
        AETHER_HOST_ERROR_EMPTY,
        AETHER_HOST_ERROR_CLOSED,
        AETHER_HOST_ERROR_STALE_GENERATION,
        AETHER_HOST_ERROR_INSUFFICIENT_CAPACITY,
        AETHER_HOST_ERROR_BUSY,
        AETHER_HOST_ERROR_GENERATION_EXHAUSTED,
        AETHER_HOST_ERROR_TRANSPORT_FAILURE
    } aether_host_error;
    typedef enum aether_host_rpc_status
    {
        AETHER_HOST_RPC_OK,
        AETHER_HOST_RPC_INVALID_ARGUMENT,
        AETHER_HOST_RPC_FULL,
        AETHER_HOST_RPC_STOPPED,
        AETHER_HOST_RPC_STALE_GENERATION,
        AETHER_HOST_RPC_IDENTITY_EXHAUSTED,
        AETHER_HOST_RPC_TRANSPORT_REJECTED,
        AETHER_HOST_RPC_UNKNOWN_REQUEST,
        AETHER_HOST_RPC_PENDING,
        AETHER_HOST_RPC_INSUFFICIENT_CAPACITY,
        AETHER_HOST_RPC_CONTRACT_MISMATCH,
        AETHER_HOST_RPC_DUPLICATE_RESPONSE,
        AETHER_HOST_RPC_LATE_RESPONSE,
        AETHER_HOST_RPC_CLOCK_REGRESSED
    } aether_host_rpc_status;
    typedef enum aether_host_rpc_state
    {
        AETHER_HOST_RPC_VACANT,
        AETHER_HOST_RPC_WAITING,
        AETHER_HOST_RPC_RESPONDED,
        AETHER_HOST_RPC_CANCELLED,
        AETHER_HOST_RPC_TIMED_OUT,
        AETHER_HOST_RPC_SHUTDOWN,
        AETHER_HOST_RPC_TRANSPORT_FAILURE
    } aether_host_rpc_state;
    typedef enum aether_host_connection_state
    {
        AETHER_HOST_CONNECTION_CLOSED,
        AETHER_HOST_CONNECTING,
        AETHER_HOST_OFFER_WAIT,
        AETHER_HOST_OFFER_PENDING,
        AETHER_HOST_ACK_PENDING,
        AETHER_HOST_ACK_WAIT,
        AETHER_HOST_READY,
        AETHER_HOST_CONNECTION_PEER_CLOSED
    } aether_host_connection_state;
    typedef struct aether_host_requirement
    {
        aether_host_status status;
        size_t size, alignment;
    } aether_host_requirement;
    typedef struct aether_host_peer
    {
        int32_t pid;
        uint32_t uid, gid;
    } aether_host_peer;
    typedef struct aether_host_policy
    {
        void *context;
        /* Optional restriction after native same-UID check. No reentry or retained views. */
        int (*authorize)(void *, aether_host_peer);
    } aether_host_policy;
    typedef struct aether_host_native_view
    {
        aether_host_status status;
        aether_host_connection_state state;
        int control_handle, wake_handle;
        short control_events;
        int last_errno;
        uint64_t generation;
        aether_host_peer peer;
    } aether_host_native_view;
    typedef struct aether_host_send_result
    {
        aether_host_error error;
        int attempted;
        aether_host_publication publication;
        aether_host_status notification;
    } aether_host_send_result;
    typedef struct aether_host_receive_result
    {
        aether_host_publication status;
        uint32_t contract_id;
        size_t size;
    } aether_host_receive_result;
    typedef struct aether_host_key
    {
        uint64_t generation, id;
    } aether_host_key;
    typedef struct aether_host_submission
    {
        aether_host_rpc_status status;
        aether_host_key key;
        aether_host_send_result send;
    } aether_host_submission;
    typedef struct aether_host_completion
    {
        aether_host_rpc_status status;
        aether_host_rpc_state state;
        uint32_t remote_status;
        size_t size;
    } aether_host_completion;
    typedef struct aether_host_request
    {
        aether_host_rpc_status status;
        aether_host_key key;
        const uint8_t *payload;
        size_t size;
    } aether_host_request;

    /* Query from the same linked ABI. Caller provides aligned exclusive raw storage;
     * no malloc/free occurs. Construct once, do not move/copy/inspect opaque objects.
     * Contexts, arrays and callbacks are externally serialized, never ISR APIs.
     * Output handle must initially be NULL and disjoint from storage; it changes only
     * on successful construction. Reinitializing an already live output is rejected. */
    aether_host_requirement aether_host_listener_requirement(void);
    aether_host_requirement aether_host_connection_requirement(void);
    aether_host_requirement aether_host_rpc_requirement(size_t pending_capacity);
    aether_host_status aether_host_listener_init(void *, size_t, aether_host_listener **);
    aether_host_status aether_host_connection_init(void *, size_t, aether_host_connection **);
    aether_host_status aether_host_rpc_init(void *, size_t, aether_host_connection *,
                                            size_t pending_capacity, uint64_t first_request_id,
                                            aether_host_rpc **);
    /* Successful destroy clears handle; NULL handle is idempotent. Connection destroy
     * and close reject while a tracker borrows it. RPC destroy rejects uncollected
     * requests, including terminal results; shutdown/fail + collect them first. */
    aether_host_status aether_host_listener_destroy(aether_host_listener **);
    aether_host_status aether_host_connection_destroy(aether_host_connection **);
    aether_host_status aether_host_rpc_destroy(aether_host_rpc **);
    aether_host_status aether_host_listener_open(aether_host_listener *, const char *,
                                                 size_t name_size);
    aether_host_status aether_host_listener_close(aether_host_listener *);
    int aether_host_listener_handle(const aether_host_listener *);
    aether_host_status aether_host_listener_accept(aether_host_listener *, aether_host_connection *,
                                                   uint32_t capacity, uint64_t generation,
                                                   aether_host_policy, uint64_t deadline_ns);
    aether_host_status aether_host_connect(aether_host_connection *, const char *, size_t name_size,
                                           uint32_t max_capacity, aether_host_policy,
                                           uint64_t deadline_ns);
    aether_host_status aether_host_progress(aether_host_connection *, uint64_t now_ns);
    aether_host_native_view aether_host_connection_view(const aether_host_connection *);
    aether_host_status aether_host_connection_close(aether_host_connection *);
    aether_host_status aether_host_consume_wake(aether_host_connection *);
    aether_host_status aether_host_notify_peer(aether_host_connection *);
    /* Raw messages include notifications routed by caller-chosen distinct contracts.
     * Published means committed even if notification fails: never resend for wake failure. */
    aether_host_send_result aether_host_send(aether_host_connection *, uint64_t expected_generation,
                                             uint32_t contract, const uint8_t *, size_t);
    aether_host_receive_result aether_host_receive(aether_host_connection *, uint8_t *,
                                                   size_t capacity);
    aether_host_send_result aether_host_shutdown_send(aether_host_connection *);
    aether_host_submission aether_host_rpc_submit(aether_host_rpc *, uint32_t contract,
                                                  const uint8_t *, size_t, int deadline_enabled,
                                                  uint64_t deadline);
    aether_host_rpc_status aether_host_rpc_cancel(aether_host_rpc *, aether_host_key);
    aether_host_rpc_status aether_host_rpc_expire(aether_host_rpc *, uint64_t tick);
    aether_host_rpc_status aether_host_rpc_accept(aether_host_rpc *, uint32_t contract,
                                                  const uint8_t *, size_t);
    aether_host_rpc_status aether_host_rpc_accept_decoded(aether_host_rpc *, aether_host_key,
                                                          uint32_t contract, uint32_t remote_status,
                                                          const uint8_t *, size_t);
    aether_host_completion aether_host_rpc_poll(const aether_host_rpc *, aether_host_key);
    aether_host_completion aether_host_rpc_collect(aether_host_rpc *, aether_host_key, uint8_t *,
                                                   size_t);
    aether_host_rpc_status aether_host_rpc_shutdown(aether_host_rpc *);
    aether_host_rpc_status aether_host_rpc_transport_failed(aether_host_rpc *);
    size_t aether_host_rpc_outstanding(const aether_host_rpc *);
    /* Decode borrows supplied frame until caller reuses it. Failure returns empty metadata. */
    aether_host_request aether_host_decode_request(const uint8_t *, size_t);
    aether_host_send_result aether_host_respond(aether_host_connection *,
                                                uint64_t expected_generation, uint32_t contract,
                                                aether_host_key, uint32_t remote_status,
                                                const uint8_t *, size_t);
#ifdef __cplusplus
}
#endif
#endif

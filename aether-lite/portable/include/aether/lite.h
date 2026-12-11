/* SPDX-License-Identifier: MIT */
#ifndef AETHER_PORTABLE_LITE_H
#define AETHER_PORTABLE_LITE_H
#include "aether/negotiation.h"
#include "aether/stream.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define AETHER_LITE_REMOTE_UNKNOWN_CONTRACT UINT32_C(0x80000001)
#define AETHER_LITE_REMOTE_HANDLER_FAILURE UINT32_C(0x80000002)
#define AETHER_LITE_REMOTE_NEGOTIATION_REQUIRED UINT32_C(0x80000003)
#define AETHER_LITE_REMOTE_PAYLOAD_LIMIT UINT32_C(0x80000004)
#define AETHER_LITE_APPLICATION_STATUS_MAX UINT32_C(0x7fffffff)
#define AETHER_LITE_RESPONSE_PREFIX 4u

    typedef enum aether_lite_status
    {
        AETHER_LITE_OK,
        AETHER_LITE_INVALID_ARGUMENT,
        AETHER_LITE_FULL,
        AETHER_LITE_DUPLICATE_CONTRACT,
        AETHER_LITE_BACKPRESSURE,
        AETHER_LITE_STOPPED,
        AETHER_LITE_MALFORMED,
        AETHER_LITE_STALE_GENERATION,
        AETHER_LITE_UNKNOWN_CONTRACT,
        AETHER_LITE_HANDLER_FAILURE,
        AETHER_LITE_BUSY,
        AETHER_LITE_NOT_NEGOTIATED,
        AETHER_LITE_PAYLOAD_LIMIT
    } aether_lite_status;

    /* Synchronous trusted callback. Return application status <= 0x7fffffff and set
     * response_size <= response_capacity. Notifications receive NULL/0 response
     * storage and must report zero bytes. Do not retain pointers, reenter the runtime,
     * mutate runtime state, throw from C++, or exceed the supplied storage/call budget. */
    typedef uint32_t (*aether_lite_handler)(void* context, aether_wire_kind kind,
                                            const uint8_t* request, size_t request_size,
                                            uint8_t* response, size_t response_capacity,
                                            size_t* response_size);

    typedef struct aether_lite_registration
    {
        uint32_t contract_id;
        aether_lite_handler handler;
        void* context;
    } aether_lite_registration;

    typedef struct aether_lite_config
    {
        uint64_t generation;
        uint32_t max_payload;
        aether_lite_registration* registrations;
        size_t registration_capacity;
        uint8_t* rx_storage;
        size_t rx_capacity;
        uint8_t* tx_storage;
        size_t tx_capacity;
        uint8_t* response_storage;
        size_t response_capacity;
    } aether_lite_config;

    /* Caller-owned local implementation state. Initialize before use; do not copy,
     * move, inspect or alter fields. Context, arrays and callback state must outlive
     * all calls/views and be externally serialized. This is not a wire structure. */
    typedef struct aether_lite_context
    {
        aether_lite_config config;
        aether_stream rx;
        size_t registration_count;
        size_t tx_size;
        size_t tx_offset;
        int valid;
        int stopped;
        int negotiation_required;
        int negotiation_complete;
        int session_started;
        uint32_t negotiated_max_payload;
        uint64_t negotiation_correlation;
        aether_negotiation_offer negotiation_offer;
    } aether_lite_context;

    typedef struct aether_lite_feed_result
    {
        aether_lite_status status;
        size_t consumed;
        size_t frames;
        size_t rejected;
    } aether_lite_feed_result;

    typedef struct aether_lite_tx_result
    {
        aether_lite_status status;
        const uint8_t* data;
        size_t size;
    } aether_lite_tx_result;

    /* All supplied storage must be disjoint from each other and context. RX/TX each
     * require overhead + max_payload bytes; max_payload >= 4; response storage >= 4.
     * Handler response capacity is min(response_capacity, max_payload) - 4. */
    aether_lite_status aether_lite_init(aether_lite_context* context, aether_lite_config config);
    aether_lite_status aether_lite_register(aether_lite_context* context, uint32_t contract_id,
                                            aether_lite_handler handler, void* handler_context);

    /* Enable control-contract negotiation before any input/output activity. Requires
     * max_payload and response scratch >=16. Existing preconfigured mode is default. */
    aether_lite_status aether_lite_require_negotiation(aether_lite_context* context);
    /* Removal requires no buffered RX and no queued TX. After success the callback
     * context may be reclaimed; callers must still serialize all runtime access. */
    aether_lite_status aether_lite_unregister(aether_lite_context* context, uint32_t contract_id);
    /* Queue one complete notification (correlation0). Full TX rejects unchanged.
     * Payload must not alias context-owned storage. Contract0 is reserved. */
    aether_lite_status aether_lite_send_notification(aether_lite_context* context,
                                                     uint32_t contract_id, const uint8_t* payload,
                                                     size_t payload_size);

    /* Bounded byte consumption and complete-frame processing. A queued response
     * returns BACKPRESSURE and accepts no further input until fully consumed.
     * Every complete frame examined counts against frame_budget, including rejected
     * semantic frames. Unconsumed input remains caller-owned. */
    aether_lite_feed_result aether_lite_feed(aether_lite_context* context, const uint8_t* input,
                                             size_t input_size, size_t byte_budget,
                                             size_t frame_budget);

    /* Borrow the pending suffix. No driver call occurs; consume only bytes actually
     * transmitted. Partial consumption never reruns handlers. Empty view is NULL/0. */
    aether_lite_tx_result aether_lite_tx_view(const aether_lite_context* context);
    aether_lite_status aether_lite_tx_consume(aether_lite_context* context, size_t count);
    /* Explicit RX timeout/interruption reset does not cancel pending TX. */
    aether_lite_status aether_lite_reset_rx(aether_lite_context* context);
    /* Stop input/registration, discard incomplete RX, preserve accepted TX for drain. */
    aether_lite_status aether_lite_shutdown(aether_lite_context* context);

#ifdef __cplusplus
}
#endif
#endif

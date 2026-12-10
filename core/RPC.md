# Caller-driven asynchronous RPC

`rpc_tracker` tracks a bounded set of asynchronous requests using the existing
inline message channel. It owns no queue or transport. Requests are copied by
`channel::send`; responses use `send_response` and the same channel API in the
opposite direction. No clocks, timers, executors, threads, blocking calls,
allocation, or completion callbacks are introduced.

Construct a tracker with an outgoing channel and a span of exclusive,
default-constructed `pending_request` entries. Both must outlive the tracker.
One tracker owns the correlation namespace for a channel generation. All
operations, including access to the channels and storage, require caller
serialization. Request, response, and completion output buffers must not alias
tracker entries or channel slots.

`submit(contract_id, payload, deadline)` accepts a request only after successful
message publication. It reserves one entry for both pending state and the eventual
completion. Rejected submissions do not consume identities or pending capacity.
Channel errors are returned as `transport_rejected` plus the exact channel error.
Acceptance means the message was locally enqueued; it does not prove remote
receipt or execution.

The caller receives request frames from the outgoing channel and uses
`decode_request` to obtain the correlation key and a borrowed payload view.
The server passes that key to `send_response`, choosing the destination channel's
current generation independently. The client receives the response from its
incoming channel and passes its contract ID and exact payload span to
`accept_response`. Each direction uses ordinary messages, without another
transport mechanism. Dispatch and service authorization remain caller concerns.

## Inline correlation representation

This is a bounded adapter representation for the foundational channel, not a
replacement for the version-negotiated serialized transport protocol. The
application must dispatch request and response message directions explicitly.
Contract IDs are carried by channel message metadata.

| Message | Offset | Width | Meaning |
|---|---:|---:|---|
| Both | 0 | 8 | Original request channel generation, unsigned little-endian |
| Both | 8 | 8 | Nonzero request ID, unsigned little-endian |
| Request | 16 | 0–48 | Application request bytes |
| Response | 16 | 4 | Application status, unsigned little-endian |
| Response | 20 | 0–44 | Application response bytes |

Both identities must be nonzero. The status is an opaque unsigned 32-bit value;
the service contract defines success and remote-error values. It is retained
without translation. Frames larger than 64 bytes or shorter than the required
prefix are rejected without changing pending state. Payloads are explicitly
copied and no pointer values are encoded. The tests include an independent
prefix vector and response-status byte-order checks.

## Completion and lifecycle

`poll(key)` returns `pending` until a terminal outcome exists. `take(key, output)`
copies a terminal response payload and releases the entry. A small output buffer
returns `insufficient_capacity` without consuming the completion. Terminal
entries occupy capacity until collected; a slow caller receives explicit
`full` submission failures rather than losing completions.

The first terminal event wins under caller serialization:

- `accept_response` records the response and its service status.
- `cancel` records local cancellation.
- `expire(now)` records timeout for enabled deadlines at or before `now`.
- `shutdown` stops new submissions and marks pending requests as shut down.
- `transport_failed` stops submissions and marks pending requests as transport failures.

Later cancellation, shutdown, or transport failure preserves existing terminal
results. Duplicate responses to retained successful completions are rejected as
`duplicate_response`. Responses to other retained terminal results are rejected
as `late_response`. After collection, the identity is unknown and cannot change
another request. A mismatched contract ID is rejected. Out-of-order responses
are correlated independently.

Cancellation and timeout do not retract an enqueued request or cancel work at
the peer. A caller retry can cause duplicate remote execution. This module does
not provide remote cancellation, exactly-once execution, retransmission, or
synchronous RPC.

Deadlines are absolute, non-wrapping values in caller-chosen monotonic ticks.
`expire` must be invoked by the caller; it rejects a backward tick without
changing state. A response processed before `expire` wins even if wall time has
passed the deadline, because the tracker does not query a clock. Already-past
deadlines complete at the next `expire` call. Callers calculating deadlines must
check their own addition for overflow.

The tracker binds the outgoing channel generation at construction. Reopening
that channel prevents further submissions through the old tracker. On disconnect
or generation change, the caller must call `transport_failed` or `shutdown`,
collect all terminal results, quiesce users, and construct a new tracker for the
new session. Responses remain scoped to the generation of their original
request. Closing a channel alone does not automatically report a transport
failure to the tracker.

Request IDs never wrap: the maximum ID can be accepted once, after which
submissions return `identity_exhausted`. The optional `first_request_id` permits
restoring a previously persisted next-ID counter; the caller must prevent reuse
of any `(generation, id)` pair. Recreating a tracker with a reset counter in the
same channel generation is unsafe if old responses can still arrive. Multiple
trackers must not share a channel session's correlation namespace. A generation
is local identity, not authorization or a globally unique connection ID.

Every accepted request has a pending entry and defined terminal transitions.
Eventual termination requires the caller to deliver responses, drive expiration,
cancel, or report shutdown/failure. Destruction does not execute implicit cleanup:
the caller must terminate and collect accepted requests before releasing tracker
storage. These are serialized host-side semantics; no thread, ISR, native IPC,
or protected-process execution claim is implied.

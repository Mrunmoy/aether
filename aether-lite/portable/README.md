# Portable C99 service runtime

`aether::lite_core` provides a bounded, caller-driven service endpoint using the
shared Aether C99 envelope codec and parser. It has no heap, global runtime state,
C++ runtime requirement, driver, clock, executor, thread or OS dependency. Every
context owns separate caller-provided registration entries, RX storage, TX storage
and response scratch space.

```sh
cmake -S aether-lite/portable -B build/lite-core -DCMAKE_BUILD_TYPE=Release
cmake --build build/lite-core
ctest --test-dir build/lite-core --output-on-failure
cmake --install build/lite-core --prefix /your/sdk
```

A C99 consumer uses `find_package(aether_lite_core 0.1 CONFIG REQUIRED)` and links
`aether::lite_core`. Its package locates `aether::wire` transitively. Standalone
configuration enables only C. If an enclosing build already provides `aether_core`,
the optional C++ interoperability test is also built; this does not add a C++
requirement to standalone firmware consumption.

This API deliberately differs from the legacy global `al_*` runtime. It uses the
`ATHR` version-1 envelope, not legacy `AA 55` framing. Existing generated legacy
service code is not automatically compatible. Preconfigured sessions remain available. An optional explicit negotiation mode
uses the shared C99 control-contract protocol before application traffic; it does
not negotiate the platform-supplied generation. Unknown envelope versions are
rejected by the common parser. No hardware or legacy-host interoperability is implied.

## Configuration and ownership

Allocate an `aether_lite_context` and call `aether_lite_init(context, config)`.
Configuration is passed by value. The caller supplies:

- A nonzero session generation and maximum envelope payload, at least four bytes.
- Registration slots and a fixed capacity; zero slots are permitted.
- RX and TX arrays, each at least `AETHER_WIRE_OVERHEAD + max_payload` bytes.
- Response scratch storage of at least four bytes.

The context, registration array and all byte arrays must be disjoint, exclusively
owned and stable in memory. Initialization checks capacities, checked extent
arithmetic and overlapping storage. Rejected initialization leaves a nonnull
context invalid. Reinitialization is an explicit destructive lifecycle transition;
it must only occur after all callers/views are quiesced and pending TX has been
drained or externally accounted for as cancelled.

Do not copy, move, inspect or change implementation fields after initialization.
All APIs and callbacks on one context are externally serialized. Independent
contexts share no mutable state. Callback contexts must remain valid for the
runtime lifetime. There is no ISR-safety claim or implicit synchronization.

`aether_lite_register(context, contract_id, handler, handler_context)` adds a unique
contract. Duplicate identifiers, exhausted slots and null handlers reject without
changing existing registrations. Identifiers directly name callable contracts;
there is no separate legacy service/method hierarchy. Contract zero is reserved for negotiation and cannot be registered.
Asynchronous/deferred server handlers are outside this initial API.

## Request and notification semantics

The runtime accepts request and notification envelope kinds only. Every envelope
must carry the configured generation. Requests require nonzero correlation IDs;
notifications require correlation zero. Other kinds, stale generations and invalid
correlation shapes are consumed and reported locally without invoking a handler or
emitting a response. Generation checking does not authenticate a peer; platform
permissions and any required transport authentication remain external.

Each handler is synchronous and receives its registered context, kind, borrowed
request bytes, response storage/capacity and an output-length pointer initialized
to zero. It must validate its application schema, remain within supplied buffers,
finish within its caller's execution budget and not reenter the runtime, mutate
runtime state or retain any borrowed pointer. C++ callbacks must not throw across
the C boundary. The effective application response capacity is
`min(response_capacity, max_payload) - 4` bytes.

Response envelopes echo request generation, correlation and contract identifiers.
Their payload is a four-byte little-endian status followed by handler response
bytes. The complete payload, including status, counts against `max_payload`:

| Status | Meaning |
| --- | --- |
| `00000000` through `7FFFFFFF` | Application-defined status; conventionally zero is success |
| `80000001` | Unknown contract; no handler ran |
| `80000002` | Handler reported an invalid output length or reserved status |
| `80000003` | Application request arrived before required negotiation completed |
| `80000004` | Application request exceeded the negotiated payload limit |
| Other values with bit 31 set | Reserved framework status space |

A handler-reported length exceeding capacity or a returned framework-reserved
status produces `80000002` with no application response bytes. This does not protect
against a trusted handler actually writing beyond its buffer; handlers remain
responsible for memory correctness. Framework errors do not rerun handlers.

Notifications receive null/zero response storage and must report zero response
bytes. A valid application status is not transmitted; notifications have no remote
completion result. Invalid handler output/status is reported locally as
`AETHER_LITE_HANDLER_FAILURE`. Unknown notification contracts return
`AETHER_LITE_UNKNOWN_CONTRACT`; neither case creates TX data.

There is no duplicate-request cache or exactly-once remote execution guarantee.
Resending a request can execute its handler again. The handler-once guarantee here
means a single dispatched request is never re-executed merely because its response
is blocked or transmitted in pieces.

## Bounded feed and TX progress

`aether_lite_feed(context, input, input_size, byte_budget, frame_budget)` reports
accepted input bytes, complete frames examined and rejected envelope/candidate
counts. At most `byte_budget` bytes and `frame_budget` complete frames are handled.
Every complete frame counts against the frame budget, including semantic rejects.
The underlying parser also bounds malformed-input resynchronization work. Input
cannot alias any context-owned memory. Keep unconsumed input and resubmit it later.
A zero frame budget performs no input processing or handler call.

Successful request processing queues one complete response and returns
`AETHER_LITE_BACKPRESSURE`. This status means TX needs draining, not that the
request failed. Further feed calls accept zero bytes until TX is empty, even if
they contain notifications. This conservative policy gives one bounded pending
response and ensures blocked output cannot cause repeat handler execution.

`aether_lite_tx_view` borrows the unsent TX suffix. Send as many bytes as the driver
accepts, then call `aether_lite_tx_consume` with exactly that count. Partial and
zero-byte consumption are valid; counts larger than the pending suffix reject
without advancing it. No driver is invoked by the runtime. Views remain stable
until consume, reinitialization or destruction; do not retain them across those
operations. Full consumption permits the next feed. A valid empty TX view is
null with size zero.

`aether_lite_reset_rx` explicitly discards partial RX after a caller-defined timeout
or interruption, preserving TX. `aether_lite_shutdown` stops input/registration,
discards incomplete RX and preserves an already accepted response for TX drain.
Repeated shutdown is harmless. The caller must eventually transmit or explicitly
account for discarded pending output before releasing storage. There are no hidden
pending deferred requests or background callbacks.

Malformed byte-stream candidates are counted by the shared parser. Complete frames
with invalid service semantics stop the current feed with an explicit local status;
the caller may feed remaining bytes afterward. Partial input does not constitute
an accepted service request. Reset/shutdown discards it; the caller should record
that interruption if its delivery accounting requires it.

## Work bounds and qualification

Registration and contract lookup scan at most the configured registration capacity.
Handlers run at most once per complete accepted frame in the explicit frame budget.
Encoding work is bounded by the configured payload limit. Parser work has the
shared codec's conservative `O((capacity + accepted bytes) * capacity)` bound.
Callback runtime is supplied by the application, not controlled by this library.
No heap allocation, recursion, queue growth or hidden blocking is performed.

Executed host checks cover two independently interleaved contexts, fragmented
input, byte/frame budgets, registration exhaustion, duplicate contracts, partial
TX and handler-once behavior, notification delivery without replies, unknown
contracts, generation/kind/correlation validation, callback-reported output bounds,
reserved statuses, explicit RX reset and shutdown while TX remains queued.
A separate C++ client test uses the bounded `rpc_tracker` and public
`stream_rpc_bridge`, feeds the C99 service one byte at a time, and correlates its
responses while TX is consumed in three-byte fragments. Two accepted requests,
client-side TX rejection and firmware TX backpressure preserve handler-once and
terminal completion accounting.

These are host-side execution tests. They do not establish firmware hardware,
UART/USB driver, RTOS, native transport negotiation or generated-IDL integration.


## Negotiation, outbound notifications and unregister

Call `aether_lite_require_negotiation` after initialization and before any input or
outbound application activity. It requires configured payload and response scratch
capacities of at least 16 bytes and rejects buffered RX/TX or an already started
session. The configuration structure is unchanged; tiny preconfigured runtimes can
still use a four-byte maximum and omit negotiation entirely.

In negotiation mode, contract-zero requests carry the shared 12-byte offer. The
runtime queues a canonical 16-byte ACK, checks version overlap, and selects the
smaller configured/offered maximum. A successful ACK commits the agreement before
TX drains; ordinary feed backpressure prevents another request being handled while
that ACK remains queued. Unsupported/malformed offers get explicit failure ACKs
and leave negotiation pending. Applications must check ACK status rather than
assuming receipt means agreement.

Before agreement, application requests receive `80000003` without handler execution;
notifications and outbound notification submission return `NOT_NEGOTIATED`. After
agreement, incoming and outgoing application payloads are checked against the
selected maximum. Oversized requests receive `80000004`; oversized notifications
reject locally. Effective handler response space is also limited by the agreement.
The RX parser remains bounded by its original configured capacity.

A byte-identical offer with the same generation/correlation can retransmit the
established ACK without changing limits. A different valid offer/correlation after
agreement gets a BUSY negotiation ACK; there is no in-place renegotiation. The
caller must coordinate a fresh generation and reinitialization for a new agreement.
The runtime neither authenticates peers nor imposes a negotiation timeout. The
client owns deadlines and late-response handling. Resetting partial RX preserves
any existing agreement; it is not a session restart.

`aether_lite_send_notification` queues one version-1 notification with the configured
generation, correlation zero and a nonzero contract. It uses the existing TX slot:
full TX returns `BACKPRESSURE` without replacing the queued frame. Successful
submission returns `OK`; it does not mean the driver or peer delivered the bytes.
Use the same TX view/partial-consume API as responses, and drain or account for the
notification before destruction. Payload limits and disjoint-storage requirements
apply. Shutdown rejects new notifications and retains already queued output.

`aether_lite_unregister` requires both RX and TX to be empty. It returns `BUSY`
while partial input, a response or a notification is buffered. Finish/drain that
work, or explicitly reset interrupted RX, before removal. Successful unregister
removes the callback reference, allowing its context to be reclaimed under the
external serialization contract. Subsequent requests get unknown-contract status;
no delayed callback remains. Registration-slot reuse is allowed before shutdown.
Unregister is also allowed after shutdown once TX is drained, enabling orderly
cleanup. It does not invalidate responses already sent or revoke platform resources.

Tests cover version disagreement and recovery, negotiated limits, duplicate ACK
retransmission, rejected renegotiation, pre-agreement rejection, outbound
notification backpressure, busy unregister with RX/TX, slot reuse and cleanup after
shutdown. The C++ RPC interoperability test now negotiates through the public span
facade, receives C99 notifications and verifies unknown-contract completion after
unregistration. Wire version-1 golden vectors remain unchanged.

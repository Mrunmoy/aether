# Direct RPC over a caller-driven byte stream

`stream_rpc_bridge` exposes a `message_sender` for an asynchronous `rpc_tracker`
and translates complete RPC messages directly into the portable wire envelope.
It has one caller-owned TX byte buffer and one caller-owned stream-decoder RX
buffer. There is no intermediate message channel, worker, driver, allocation,
clock, implicit connection establishment, or background progress.

Construct the bridge with a nonzero session generation and disjoint exclusive
TX/RX spans. Each must hold `k_wire_overhead + max_payload` bytes. The maximum
wire payload is configurable from 4 through 48 bytes; default storage is 84
bytes per direction. Invalid configuration reports generation zero and rejects
operations. The bridge, storage, and decoder context must outlive its sender and
tracker. All access is caller-serialized, including transport/device activity.

```cpp
aether::core::stream_rpc_bridge bridge(generation, tx_storage, rx_storage);
aether::core::rpc_tracker tracker(bridge.sender(), pending_entries);
```

## Envelope mapping and C99 interoperability

A tracker submission contains its local 16-byte generation/request-ID prefix.
The bridge validates and removes that prefix, then encodes a `REQUEST` envelope
with generation, correlation ID, and contract ID in wire metadata. The envelope
payload is only the application request bytes; correlation is not duplicated.
The application payload limit is the configured wire maximum, at most 48 bytes.

An incoming `RESPONSE` envelope echoes that metadata. Its payload consists of
four unsigned little-endian remote-status bytes followed by application response
bytes. The bridge passes decoded metadata, status, and the borrowed application
span directly to `rpc_tracker::accept_response(key, contract_id, status, payload)`.
The tracker copies accepted response bytes before the bridge retires the decoder
view. At the default wire maximum, the application response limit is 44 bytes;
smaller maxima reserve four bytes for status.

This representation is shared with the portable C99 service runtime. The bridge
uses the common wire and stream implementations, not legacy Aether-lite framing.
It is a client-side request/response bridge; notifications and other wire kinds
are reported as rejected kinds. It does not route them to application handlers.

## TX acceptance and partial writes

Submission is accepted only after a complete envelope has been encoded into TX
storage. Until every byte is consumed, another submission returns `full` without
acceptance or identity consumption. `tx_view()` borrows the remaining bytes.
Write a prefix through the injected serial/USB transport, then call
`tx_consume(actual_bytes_written)`. Excess consumption is rejected without changing
state. Do not consume bytes merely because a write was attempted. A borrowed view
expires on consume, another accepted send, abort, or destruction.

Acceptance means local TX retention, not peer receipt or remote execution. A
cancelled or timed-out RPC does not retract a partially transmitted request;
ordinary RPC cancellation remains local. The application must continue transport
progress or explicitly abort the session. This bridge invokes no server handler,
so retrying publication cannot implicitly rerun one; server-side response retention
and handler execution remain the server runtime's responsibilities.

## Bounded receive progress and accounting

`feed(tracker, input, byte_budget, frame_budget)` consumes at most the byte budget
and dispatches at most the frame budget. Re-feed any unconsumed suffix. A zero
frame budget consumes nothing. Buffered decoder suffixes may yield frames without
consuming new input, including with a zero byte budget. Input must not alias RX
storage. Application response views never escape the feed call.

Every valid envelope receives exactly one per-call disposition: completed,
wrong kind, stale generation, malformed response, late response, duplicate,
unknown request, contract mismatch, or another explicit RPC rejection. Decoder
rejections are counted separately. `last_rpc_status` describes the last response
passed to the tracker; it remains `ok` if none was passed. Overall `ok` means
bounded processing completed, not that every received envelope was accepted.
Accumulate counters externally if campaign totals are required.

Wrong or malformed frames do not silently remove pending RPC entries. A request
remains pending until a valid response, caller-driven expiration/cancellation,
shutdown, or transport failure completes it. Existing terminal entries retain
their first outcome. Duplicate/late/unknown replies cannot replace another
request's result.

Bridge work includes bounded wire encoding, stream parsing, and at most
`frame_budget` scans of the tracker's configured pending capacity. The stream
decoder's documented parsing bound still applies; this is not a constant-time
or wait-free claim. No receive call waits for bytes or for a peer.

## Failure and lifetime

`abort(tracker)` calls `tracker.transport_failed()`, discards TX/RX buffered bytes,
and permanently stops the bridge. Previously terminal completions remain
collectable; pending ones become transport failures. The caller must stop native
I/O and device access to borrowed spans before aborting or destroying storage.
Abort is explicit and idempotent; it does not reconnect. Start a new bridge/tracker
with a fresh session generation after old users and I/O are quiesced.

The caller must pass the tracker bound to this bridge when feeding or aborting;
the bridge does not own or discover trackers. Generation identities are scoped
by the caller's transport session, not authentication credentials.

Tests cover partial TX and rejected-send identity preservation, exact maxima,
fragmented and concatenated responses, frame/byte budgets, out-of-order results,
malformed/unknown/late/duplicate replies, generation/contract mismatch, copied
response lifetime, and abort with pending TX/RX. Execution is a host-side protocol
model; no physical serial or USB hardware qualification is implied.

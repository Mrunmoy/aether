# Incremental envelope decoding

`stream_decoder` adds caller-driven incremental input to the [wire envelope](WIRE.md).
It is an injected byte-stream parser, not a UART/USB driver, serial connection,
transport handshake, clock, executor or concurrent queue. There is no allocation.

Construct it with exclusive caller-owned byte storage and a maximum payload.
Storage must hold at least `k_wire_overhead + max_payload` bytes; the parser uses
only that prefix even if more storage is provided. Invalid or undersized storage
causes operations to return `invalid_argument`. Storage and parser must not move
while views or calls are active. All operations require caller serialization.
Input must be valid, stable for the call, and disjoint from the parser's storage;
overlap is rejected before state changes.

## Progress and backpressure

`feed(input, byte_budget)` consumes at most the smaller of input size and the byte
budget. The returned `consumed` is the number of input bytes accepted during this
call. Unconsumed bytes belong to the caller and must be supplied again. The result
is `progress` until an entire validated envelope is available, then `frame_ready`.
The returned decoded frame borrows parser storage. It remains stable until the
caller explicitly calls `consume()` or `reset()`.

While a frame is ready, additional feed calls accept zero bytes and return that
same frame. This is explicit backpressure: no ready payload can be overwritten by
more input. `consume()` retires the current envelope; if resynchronization had
already buffered trailing bytes, it preserves them for the next feed. Thus an
empty input and zero byte budget may still yield a complete buffered frame.
Calling consume without a ready frame returns `no_frame`.

The caller must complete its use of every borrowed view before consume or reset.
Dispatch and ownership transfer are caller responsibilities. The parser does not
silently acknowledge delivery, advance endpoint state or execute callbacks.

## Invalid input and recovery

Leading noise is discarded while preserving partial `ATHR` magic prefixes. Once
32 header bytes are available, the shared wire decoder validates magic, version,
kind, reserved fields, generation and configured payload bound. Length arithmetic
and CRC are therefore governed by the same codec as standalone envelopes.

A rejected header or complete envelope increments the call's `rejected` count.
It then searches the buffered suffix, beginning after the rejected start, for the
next full or partial magic prefix. A complete candidate within rejected content
is validated normally. Partial candidates remain buffered until more bytes arrive.
This retains possible valid envelopes inside a corrupted envelope instead of
blindly discarding its entire advertised extent. Noise skipped before a candidate
header is not counted as a rejected envelope. Rejection counts saturate at
`size_t` maximum rather than wrapping.

CRC is not authentication: a complete valid envelope embedded in rejected bytes
can be accepted during resynchronization. Application authorization, generation
validation and schema validation still apply. This parser does not infer original
sender intent or authenticate byte boundaries.

An incomplete but plausible envelope may wait indefinitely if the source stops.
The caller supplies its own deadline or interruption policy and calls `reset()`
to discard buffered input and invalidate any ready view. Timeout does not fabricate
a successful delivery. After reset, new input starts fresh magic synchronization.
A transport that deliberately discards an incomplete prefix should record that
outcome separately from CRC/header rejection counts.

## Storage and work bounds

Let `C = k_wire_overhead + max_payload`, and `B` be the accepted byte budget.
Storage is exactly C bytes plus the decoder object. No loop recurses. Each rejection
removes at least one buffered byte; each input step accepts one byte. Candidate
search and compaction each examine at most C bytes, and CRC verification examines
at most C bytes with eight fixed bit iterations per byte. A conservative local
per-call work bound is `O((C + B) * C)`, including rescanning a suffix retained from
a previous envelope. This deliberately simple algorithm is bounded but not claimed
to be linear-time, lock-free, wait-free or suitable for large ISR budgets. Choose
small message limits and byte budgets appropriate to the execution context. A zero
byte budget prevents new input but can still process a retained suffix.

Tests exercise every two-part split, single-byte budgets, concatenated envelopes,
ready-frame backpressure and view stability, leading noise, CRC rejection and
recovery, nested valid candidates with trailing suffix preservation, caller reset
after truncated input, unknown versions, oversized lengths, alias rejection and
minimum/invalid storage. These are in-memory functional tests, not hardware serial
or USB execution evidence.

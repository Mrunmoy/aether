# Bounded inline message channel

This C++20 core target has no ecosystem or operating-system dependencies.
Its wire/stream APIs share the independently consumable C99 `aether::wire` library.
It provides one unidirectional FIFO channel backed by caller-owned message slots.
It is independently buildable while the hosted library migration is in progress:

```sh
cmake -S core -B build/core -DCMAKE_BUILD_TYPE=Release
cmake --build build/core
ctest --test-dir build/core --output-on-failure
```

Link `aether::core` and include `aether/core/channel.hpp`. Construct `channel`
with a span of exclusive `message_slot` storage. A single slot is sufficient;
storage can be a compile-time array or an externally supplied runtime span.
Each slot accommodates up to 64 bytes, including an empty payload. The core
never allocates storage. Each operation does constant work or copies at most
64 bytes. All result-returning APIs require checking their result.

`send(generation, contract_id, payload)` copies a complete message before
making it available. A full channel rejects the send without changing its
contents. The caller can reuse its input immediately after successful send.
`receive(generation, output)` copies and removes the oldest message only if
the output is large enough; otherwise the message remains queued and the
output is unchanged. Output metadata is valid only on success.

`close(generation)` rejects further sends but preserves accepted messages for
draining. Once closed and empty, `reopen()` starts a new generation. Old
generation values are rejected for sends, receives, and close. The generation
never wraps: exhaustion permanently prevents reopen. This guard is implemented
but a full 64-bit exhaustion run has not been executed. A generation identifies
a session of one channel object, not a globally unique endpoint or authorization
token. Destruction ends the channel and discards any remaining copied messages;
there are no external payload leases or ownership callbacks in this API.

All access is serialized by the caller, including queries, close, reopen, and
destruction. Storage must outlive the channel. Input and output spans must refer
to valid memory and must not overlap channel slot storage. Slots must not be
changed or accessed independently while in use. This is a compatible-address-
space API with trusted storage, not a shared-memory trust boundary. There are
no atomics, blocking operations, background threads, notifications, RPC,
shared-buffer transfers, or platform-specific synchronization in this module.
Concurrent or interrupt use requires external synchronization appropriate to
the platform; no lock-free, wait-free, or interrupt-safety claim is made.

The standalone tests keep checks enabled in Release builds and exercise empty
and capacity-one storage, maximum and oversized payloads, full rejection,
undersized receives, close/drain/reopen, stale generations, independent
contexts, and repeated FIFO wrap. The tests report actual object sizes for
the selected compiler ABI; these sizes are not a wire format.

Additional portable modules are documented separately:

- [Native readiness and endpoint registration](ENDPOINTS.md).
- [Versioned bounded wire envelopes](WIRE.md).
- [Caller-driven asynchronous RPC](RPC.md).
- [Optional synchronous driver](BLOCKING.md).
- [Shared-buffer ownership ledger](OWNERSHIP.md).
- [Independent subscription progress](PUBSUB.md).
- [Incremental stream framing](STREAM.md).

These modules remain opt-in building blocks with explicit caller serialization.
The default root build selects these independent modules. Optional native Linux
IPC and C99 service targets are selectable separately; `tools/build.sh` exercises
their public contracts without mandatory ecosystem dependencies.

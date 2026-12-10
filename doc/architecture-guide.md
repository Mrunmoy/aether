# Portable communication architecture

Aether is a set of bounded communication components. An application selects the
components it needs and owns their storage, scheduling and lifetime. Core calls
are serialized by the caller; the core creates no task, worker, allocator or
implicit event loop.

```mermaid
flowchart TD
    App[Application and generated contracts] --> RPC[Async RPC and subscriptions]
    App --> Direct[Direct message sender / native notification]
    RPC --> Transport[Selected communication transport]
    Direct --> Transport
    Transport --> Local[Caller-owned local channel]
    Transport --> Shared[Native shared-memory lanes]
    Transport --> Stream[Bounded byte-stream pump]
    App --> Ledger[Shared-buffer ownership ledger]
    Ledger --> Platform[Platform authorization / mapping / reclaim]
    Shared --> Platform
    Stream --> Driver[Injected device read/write]
    Executor[Optional external executor] -. drives readiness and deadlines .-> App
```

## State and lifetime

| Component | Caller supplies | Meaning of successful operation |
|---|---|---|
| Local channel | Exclusive fixed slots | Entire inline payload accepted/copied |
| Message sender | Nonowning complete-publication callback | Accepted once; not a delivery guarantee |
| Endpoint registry | Entries and authorization/native-notify callbacks | Readiness recorded; delivery has a separate error outcome |
| RPC tracker | Sender and bounded pending entries | Request published and terminal-result storage reserved |
| Ownership ledger | Resources, leases and privileged callbacks | Reference change committed; reclamation can remain pending |
| Publisher | Subscriptions and independently bounded destination queues | Per-destination delivery/rejection and leases accounted |
| Stream bridge/pump | Parser/TX/RX storage and nonblocking I/O callbacks | Only the reported bytes/frames advanced |

No borrowed context or storage may be destroyed while an operation or handle can
still access it. Generation checks prevent stale identities within the documented
resource lifetime; they do not establish global uniqueness after destroying and
recreating all state. The platform must persist or assign appropriate session
identities across process replacement. Destruction is not an implicit drain.

## Transport choice

Local channels are ordinary serialized C++ objects. Shared channels use pointer-free
fixed layouts and interprocess release/acquire publication under the documented
Linux/compiler/atomic contract. Each lane has one producer and one consumer;
other concurrency must be serialized outside the lane. Native Linux IPC creates
one lane per direction and exposes separate control and readiness handles.

A stream carries the versioned ATHR envelope, with checked length, explicit
little-endian metadata and CRC. A native inline RPC uses its own documented
16/20-byte request/response prefixes. These are distinct layers; do not send a
native frame to a byte-stream peer without the bridge. CRC detects corruption and
is not authentication. Shared-memory layout checks do not defend against a peer
that can arbitrarily rewrite its mapping.

The injected byte pump retains only partial transport bytes. It does not enqueue
another complete-message copy. The Linux serial adapter is an optional fd/termios
boundary; physical USB discovery, device ownership and reconnect policy remain
with the application.

## Progress, backpressure and shutdown

Progress is explicit and bounded. The caller supplies deadlines and drives
connection handshakes, RPC expiry, parser assembly timeouts and stop/drain.
An optional executor can dispatch readiness without owning another payload queue.
The core does not intercept direct native notifications where no message/RPC layer
is needed. Use the optional blocking adapter only where the platform permits it.

A full destination rejects according to its public contract. Pub/sub returns
independent results, so a slow storage consumer cannot block unrelated consumers
or retain their references. Cancellation terminates the local wait; it does not
retract an already published request or stop remote side effects.

Close producers after final sends, drain accepted work, stop device/consumer access,
then release references and mappings. Peer death permits held-lease retirement only
after privileged quiescence proof. Reclaim failures retain a bounded explicit retry
state. Native wake errors after publication do not undo committed messages.

See [the adoption guide](AdoptionGuide.md), [wire format](../protocol/README.md),
[ownership](../core/OWNERSHIP.md), [native IPC](../transports/linux_ipc/README.md)
and [integration acceptance](../docs/INTEGRATED_ACCEPTANCE.md) for exact contracts.
The [capability matrix](../docs/CAPABILITIES.md) separates implementation from actual
target execution and final release acceptance.

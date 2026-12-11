# Caller-driven Linux IPC

`aether::linux_ipc` establishes a local, duplex bounded communication session
without a receiver thread, executor or application staging queue. The caller
owns `ipc_listener`, `ipc_connection`, its event loop, deadlines and RPC storage.
This adapter uses public `aether::core` and `aether::shared_memory` APIs. It does
not depend on Aeolus or Ouroboros and does not qualify their final integration.

Each session owns one nonblocking Unix `SOCK_SEQPACKET` control connection, one
size-sealed memfd mapping holding two shared SPSC lanes, and two nonblocking
eventfds (one wake handle per endpoint). The server passes the memory and event
handles once using `SCM_RIGHTS`; the client acknowledges successful attachment.
The control socket carries only this bounded handshake and then peer-liveness
information. Application messages are copied directly into the existing shared
lane, once, and copied out by `shared_channel::receive`; the adapter adds no
payload copy or queue. Core RPC framing retains its existing stack framing and
caller-owned pending/completion storage. This is not a zero-copy payload API.

## Build and consume

Install the current core and shared-memory packages first, then:

```sh
cmake -S transports/linux_ipc -B build/linux-ipc \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/installed/packages
cmake --build build/linux-ipc --parallel 2
ctest --test-dir build/linux-ipc --output-on-failure
cmake --install build/linux-ipc --prefix /path/to/installed/packages
```

A consumer uses `find_package(aether_linux_ipc 0.1 CONFIG REQUIRED)` and links
`aether::linux_ipc`. The package resolves core/shared-memory dependencies through
CMake; it does not require their source trees. Existing CMake targets are also
accepted when this directory is added to a larger build. The optional runner
uses `AETHER_LINUX_IPC_PREFIX` and `AETHER_LINUX_IPC_BUILD_DIR`.

Linux C++20 and Linux interprocess lock-free atomics qualified by the underlying
shared-memory package are required. No other OS, ARM execution or RTOS support
is claimed for this native adapter. Setup uses kernel allocations (`socket`,
`memfd_create`, `mmap`, `eventfd`); it does not use the application heap. Socket
operations never wait for peer I/O, but allocation/page faults/syscalls are not
hard-real-time operations.

## Establishment and event-loop contract

1. `listener.open(name)` binds a Linux abstract Unix name, without a leading NUL.
   Names are 1–107 bytes without embedded NULs. There is no filesystem node to
   unlink and no replacement of existing listeners. Native descriptors have
   `CLOEXEC`; retaining duplicated/inherited descriptors can defer peer-death
   detection and kernel-resource cleanup.
2. A client calls `start_connect(name, maximum_capacity, policy, deadline_ns)`
   and immediately calls `progress(now_ns)`. Absolute nonzero deadlines and all
   subsequent `now_ns` values use the same caller-owned monotonic clock domain.
   The caller schedules its own timeout; an idle connection does not expire
   until driven. `close()` cancels any pending setup.
3. On listener readability, call `accept(destination, {capacity, generation},
   policy, deadline_ns)`. It accepts at most one peer. `pending` with a closed
   destination means the accept queue is empty; `pending` with `offer_pending`
   means a peer was accepted and its bounded resources were created. Capacity
   must be a power of two in [1, 65536]. A client's maximum bounds mapping size
   before attachment. The caller limits simultaneous connection objects.
4. Call `progress` on control-handle readiness, using `control_events()` as the
   poll interest, and on the setup deadline. Each call makes one state-machine
   step; pending setup is resumable. Linux may reject a nonblocking Unix connect
   with `EAGAIN` when the listen backlog is full. Then `control_events()==0`:
   **exclude the control descriptor from polling and retry via a caller timer**.
   Polling an unconnected socket's HUP repeatedly would otherwise busy-loop.
5. Once ready, register the control descriptor for readable/HUP/error events and
   `wake_handle()` for readability. Keep checking control liveness even when the
   shared lanes are empty. The handles are borrowed: do not close, change flags,
   duplicate for unrelated users, or independently consume their data. Never
   keep a registration across `close()`; an OS may immediately reuse fd numbers.

All methods, callbacks, borrowed core senders and teardown on one connection
require external serialization. One producer and one consumer own each lane.
No method may race `close`, reconnect, attachment or callback reentry. The adapter
has no implicit dispatcher thread and does not integrate itself into an event
loop. `progress` uses a zero-time `poll` only for an OS-reported in-progress
connect; steady-state polling and wait policy remain entirely with the caller.

## Wakeups and backpressure

The safe default `send` (and default `sender()`) commits directly to the bounded shared lane, then writes the
peer's eventfd. For batching, `send_unnotified()` or `sender(ipc_wake_mode::caller_managed)`
publishes without any wake syscall. The caller **must call `notify_peer()` once
after any accepted batch before returning to wait**, including a partially
accepted batch followed by full/error/cancellation. The adapter cannot infer
when an application batch ends. Do not suppress that wake based on an earlier
empty/nonempty snapshot: a consumer can drain between the snapshot and the next
publication. The default remains wake-per-publication for callers that do not
choose this explicit obligation.

A full lane rejects publication without notification. An eventfd
counter coalesces notifications; saturation already guarantees readability and
is treated as successful notification. It carries no messages or message count
that an application should interpret as queue occupancy.

On wake readiness, call **`consume_wake` before draining messages**, then receive
until `empty`/`closed`, retry any blocked outgoing publication, and only then
wait again. Clearing a wake after observing an empty queue could discard a
concurrent publication's wake, so that ordering is invalid. If output capacity
is insufficient, the message remains queued: retry with a sufficient output
buffer before waiting. New publication after wake consumption either becomes
visible during drain or leaves the eventfd readable. The producer's shared
publication precedes its signal. If it dies between those operations, control
HUP wakes the caller, which must perform a final shared-data drain.

Receive does not signal automatically. If a peer can be blocked on a full lane,
call `notify_peer()` **once after a drain batch** to announce returned capacity.
The same endpoint wake handle signals data, available space and explicit
application wakes. Retry predicates instead of interpreting a wake as ownership
of a slot. This avoids an unconditional extra eventfd write per receive. A
request-response peer's response can itself supply the necessary wake.

`ipc_send_result.publication == ok` always means accepted, even if its separate
`notification` status reports a native failure. Never retry that message based
on a wake failure. The borrowed default `sender()` obeys the core sender contract and
returns `ok` for committed publication; inspect `last_errno()` for a latched
native error and use explicit notification/liveness/recovery policy. Signal
interruption of a wake write is retried; no internal blocking wait is performed.
No syscall-count or context-switch minimum is claimed: caller batching and
polling strategy determine scheduling costs.

## Shutdown, failure and reconnect

`shutdown_send()` closes the producer lane after its final message and signals
the peer. Queued messages remain drainable, then the peer receives `closed`.
Complete the application-level shutdown protocol before calling `close()` if
acknowledged delivery is required. Closing the control socket is not proof of
RPC completion or shared-buffer ownership return.

On ready-session control EOF, `progress()` returns `peer_closed`, disables new
publication and reports generation zero, but retains the mapping for a final
drain of committed messages. A crashed producer may leave an **empty**, rather
than gracefully closed, shared lane: application termination comes from the
control state. A crash cannot promise publication of an operation interrupted
before its shared commit. Propagate peer failure to pending core RPCs with
`rpc_tracker::transport_failed()`; cancellation and deadlines remain core/caller
operations. The transport does not retry RPCs or infer idempotency.

`close()` is idempotent and releases local descriptors/mapping, including partial
setup failures. Kernel resources survive only while another endpoint holds
references. Unregister native handles and quiesce all users before close. Reuse
a closed object for a fresh connection, not a live one. The server supplies a
nonzero generation and must not reuse it while any old sender/request identity
can survive. Old sender calls with an old generation are rejected after reconnect;
create fresh RPC trackers for the new session. The adapter does not persist
service epochs across restart or assign globally unique identities.

## Identity and security boundary

Both sides query Linux `SO_PEERCRED` before accepting resource access and require
the peer UID to equal the current effective UID. An optional policy callback can
further restrict the reported PID/UID/GID; it cannot broaden the same-UID rule.
A denied peer is closed before mapping/descriptor exchange. These are kernel
local credentials at connection establishment, not cryptographic identities,
executable attestation, permanent PID identity or an authorization service.
Abstract socket names have no filesystem permission protection; another process
can occupy a name. Restrict peer policy and deployment namespaces accordingly.

This shared-memory transport is for cooperative authorized same-user peers.
Size seals prevent later memfd resizing; layout/capacity/generation and descriptor
counts are checked before attachment. Truncated/unexpected descriptor offers
are rejected and received descriptors closed. Writable shared metadata and lane
contents are not protected from an authorized peer that deliberately mutates
another role's data. Event handles are trusted cooperative-peer capabilities;
this is not a hostile-peer sandbox, MMU isolation scheme, revocation protocol or
cross-user IPC implementation.

## Qualification

`tests/linux_ipc_test.cpp` includes actual `fork`+`exec` clients, so protocol
participants do not inherit active shared mappings or transport descriptors.
The test covers 2000 asynchronous core RPC request/response cycles in batches of eight
(one request-batch and one response-batch wake), capacity-one backpressure, eight-publication/one-counter-increment batching,
wake-before-drain ordering, eventfd saturation,
graceful shutdown, setup expiry/cancellation, denied policy, oversized/invalid
resource offers, truncated ancillary descriptor cleanup, listen-backlog retry,
SIGKILL peer death with final-data drain, two reconnects, stale generation rejection,
fd-count restoration and one thread per process. The test prints total fixture
context switches; those include process startup and application poll decisions.

The shared mapping and RPC logic use real public implementations. Malformed-peer
fixtures exercise rejection only and are not substitutes for the actual process
runs. No Aeolus/Ouroboros integration, shared-buffer producer ownership transfer,
subscription routing or full DAQ release acceptance is inferred from this adapter's
qualification. See `evidence/` for exact local commands and results.

Native semantics follow the Linux man-pages project:
[Unix sockets](https://man7.org/linux/man-pages/man7/unix.7.html),
[eventfd](https://man7.org/linux/man-pages/man2/eventfd.2.html), and
[memfd](https://man7.org/linux/man-pages/man2/memfd_create.2.html).

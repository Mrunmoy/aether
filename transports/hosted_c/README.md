# Caller-owned hosted C ABI

`aether/hosted.h` is a C99 header over the public C++20 Linux IPC and bounded RPC
APIs. It exposes caller-owned opaque listener/connection/tracker objects, native
readiness, raw messages/notifications, and asynchronous RPC. It does not allocate
application storage, create receiver threads, add message queues, start an event
loop, or hide clocks/waits. Native Linux connection establishment still owns
kernel sockets, eventfds and mapped shared regions. The C++ implementation/runtime
is required at link time; C consumers do not require C++ source or syntax.

This is a new explicitly caller-driven API, **not ABI/wire compatibility with
`aether_ipc.h`**. Old implicit receiver-thread callbacks and blocking calls are not
preserved. It currently targets Linux; the name does not claim native macOS or
Windows qualification. IDs, payloads and peer policy follow the native Linux
adapter, not the serial ATHR envelope.

## Storage and lifetime

Query `aether_host_*_requirement()` from the linked library. It returns the exact
required bytes/alignment for that ABI. RPC requirements include the opaque tracker
and 1–65,536 pending entries, with checked size arithmetic. Supply exclusive live
raw bytes aligned to that requirement; `init` performs placement construction,
never malloc. C99 callers can reserve a fixed byte array with sufficient extra
alignment room and choose an aligned address using `uintptr_t` (see the fixture).
Do not hard-code a C++ object's size, cast a guessed structure, use a C compiler's
unrelated alignment assumption, or serialize/copy/move initialized opaque storage.

Output handles must initially be NULL, outside the supplied storage. Argument,
alignment, insufficient-storage and state failures leave them unchanged. Storage
must not already hold another live object; the caller owns that invariant. The
RPC object/entry region must not overlap its connection object. All payloads,
output buffers, handle variables, callbacks and object storage must have valid
lifetimes and be disjoint where the API may write. Handles must be NULL or live
values returned by these functions; arbitrary or stale pointers are not validated
as capabilities. APIs are externally serialized, not ISR entry points.

A connection permits exactly one tracker at a time. While borrowed, close/destroy
returns `BUSY`. A tracker with accepted requests (including terminal-but-uncollected
results) also refuses destruction. On shutdown or transport failure, mark pending
requests terminal, collect every key, destroy the tracker, then close/destroy the
connection. Successful destroy clears the caller handle; destroying an already
NULL handle is idempotent. Native handles and decode views are borrowed and must
not survive their backing object/frame or an operation that invalidates them.

A recreated tracker must use a `first_request_id` above the highest accepted ID
previously used on that connection generation. The wrapper rejects local counter
reuse; exhaustion does not wrap. A new connection generation permits a new counter.
The platform must still guarantee generation uniqueness across connection/object
replacement and stale external data: a local wrapper cannot track all past sessions.

## Caller-driven operation

1. Construct listener/connection storage. `listener_open` or `connect` starts native
   setup; `listener_accept` accepts at most one peer into a closed connection.
   Names use explicit pointer/length. Optional C policy callbacks add restrictions
   after the transport's mandatory same-effective-UID check. Their context must
   outlive setup and must not throw/reenter the object from C++ callers.
2. Poll the borrowed listener handle and the connection view's control handle,
   event mask and wake handle. Call `progress(now_ns)` using a monotonic caller
   clock and a timer for setup deadlines. Handles/interests can change; refresh
   the view after progress. There is no internally scheduled progress.
3. Once ready, initialize a tracker. Submit directly to the native shared lane;
   the caller later receives messages, demultiplexes configured notification
   contracts, and calls `rpc_accept` or `rpc_accept_decoded` for responses.
   A server receives/decode-borrows requests, executes its bounded handler, and
   calls `respond` with its retained key/data. If publication is full, retain
   prepared output and retry publication without rerunning the handler.
4. Clear native wake readiness before draining receive; call `notify_peer` after
   freeing receive capacity so a blocked producer can retry. All input/output
   buffers belong to the caller. `decode_request` borrows its input until reuse;
   failure returns an empty key/view. Insufficient receive capacity does not consume
   the native message. RPC insufficient output capacity retains its completion.
5. Drive cancel/expire explicitly. Cancellation/timeouts are local; they do not
   retract accepted output or prevent remote execution. Collect each terminal
   result exactly once. `rpc_outstanding` counts entries still owned by the caller,
   including cancelled/timed-out/completed entries. Observe connection failure,
   call `rpc_transport_failed`, collect, destroy and then close as appropriate.

Raw send/receive supports notifications using caller-chosen contract IDs distinct
from RPC response routes. No high-bit namespace is reserved by this API; payloads
are at most 64 bytes, RPC application requests/responses at most 48/44. The native
control protocol, shared layout and correlated request/response encoding remain
those of `aether::linux_ipc` and `aether::core`.

## Acceptance versus wake failure

`aether_host_send_result` reports independent fields:

- `attempted`: whether the underlying native publication was attempted.
- `error`: validation/core transport outcome.
- `publication`: whether the message was committed to the shared lane.
- `notification`: the later wake result, separately from commitment.

`PUBLISHED` is accepted even if `notification` fails. Never retry an accepted
message merely because its wake failed; drive liveness/readiness recovery or notify
separately. RPC submit reserves its pending entry on accepted publication and
returns the same native wake outcome. Full/invalid/stale rejection creates no
accepted request. Tracker-table rejection can return `attempted=0`; publication
and notification fields then describe no operation, so inspect the RPC status
first. This fixture observes normal wakes and full-lane rejection, not an injected
native wake failure. All enum mappings and payload constants have compile-time
correspondence checks against the underlying C++ API.

## Build and qualify

```sh
cmake -S transports/hosted_c -B /tmp/aether-hosted-c \
  -DAETHER_SOURCE_ROOT="$PWD" -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-hosted-c -j2
ctest --test-dir /tmp/aether-hosted-c --output-on-failure
cmake --install /tmp/aether-hosted-c --prefix /tmp/aether-host-sdk
```

An enclosing build can supply `aether::linux_ipc`. Installed consumers use
`find_package(aether_hosted_c 0.1 CONFIG REQUIRED)` / `aether::hosted_c`; a standalone
C99 CMake consumer fixture is under `tests/consumer`. Its sources compile with the
C compiler and the final static link uses a C++ linker for the implementation.
`aether::hosted_c_shared` additionally provides `libaether_hosted_c.so.2` with
versioned public C symbols only; C++ implementation symbols are hidden by an ELF
version script. The shared consumer compiles and links with the C compiler. Any
implementation runtime dependencies are carried by the shared library, not by
application source (the validated GCC release binary needs only libc).
The static target remains available with its explicit C++ link dependency closure.

`AETHER_HOSTED_C_SHARED=ON` (default for this Linux module) enables PIC only on
its core/wire/shared-memory/Linux-IPC static dependency closure and exports that
build property into their installed package metadata. Standalone embedded builds
are unaffected. A shared adapter build using independently installed archives
requires their exported `POSITION_INDEPENDENT_CODE` certification; archives lacking
it reject configuration. Rebuild the SDK from source with this module enabled, or
choose `AETHER_HOSTED_C_SHARED=OFF` for static-only output. Merely setting a global
PIC flag while consuming an existing archive cannot rebuild or certify it. The
shared link also rejects unresolved symbols and text relocations.

The installed consumer fixture runs both static and shared variants by default.
Set `AETHER_HOSTED_CONSUMER_SHARED_ONLY=ON` to configure it with language C only
(no C++ compiler required). For example:

```sh
cmake -S transports/hosted_c/tests/consumer -B /tmp/aether-host-consumer \
  -DCMAKE_PREFIX_PATH=/tmp/aether-host-sdk \
  -DAETHER_HOSTED_CONSUMER_SHARED_ONLY=ON
cmake --build /tmp/aether-host-consumer
ctest --test-dir /tmp/aether-host-consumer --output-on-failure
```

The shared ABI test compares every dynamic export against the public header,
requiring exactly its versioned `aether_host_*` functions and no exported C++ API.
The `.so` is a new ABI version 2 implementation; it does not preserve legacy C ABI
symbols or native-layout protocol compatibility.

The bounded native fixture compiles both server and client as strict C99 and
fork/execs the client. It checks size/alignment failures, live connection/tracker
ownership, raw 64-byte notifications/full lanes, four concurrent requests with
reverse replies, cancellation/expiry/late rejection, retained short-buffer
completions, metadata accept, explicit transport-failure outcomes, correlation
counter reuse rejection and graceful native shutdown. No library-global runtime
state is copied across fork; exec constructs the client's own context from fresh
caller storage. Native Unix sockets require suitable execution permissions.

Development GCC 11.4 native execution, Clang 20.1 ASan/UBSan execution and the
installed-package consumer passed. The preserved C compile flags show `-std=c99`
and only the public hosted-C include directory for the test translation unit.
Logs, binary hashes and direct library undefined symbols are preserved under
`evidence/development-*`. No allocator symbols occur among the facade's direct
undefined references; this does not establish that all dependent Linux/kernel or
libc behavior is allocation-free. Evidence is finite, unpinned development
qualification, not legacy ABI compatibility, native wake-failure injection or
endurance qualification.

Shared packaging development validation: GCC 11.4 native tests passed 3/3,
including exact verification of 34 versioned public functions; installed static
and shared consumers passed 2/2, and a separately configured C-language-only
consumer passed 1/1. A separate adapter build against the installed PIC-certified
SDK passed. An older uncertified SDK correctly rejected shared configuration,
while its static-only adapter build passed. GCC ASan/UBSan tests passed 3/3 with
sanitizer flags supplied to both executable and shared link steps; no production
link checks were disabled. Clang sanitizer shared linking is not qualified by
these observations: it requires an explicitly linked compatible sanitizer runtime
(for example the toolchain's shared ASan runtime), including its runtime loader
search path, to satisfy `--no-undefined`. Do not remove that link check to mask a
missing sanitizer runtime. No runtime C++ implementation source changed.

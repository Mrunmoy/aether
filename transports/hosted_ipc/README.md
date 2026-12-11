# Caller-driven macOS and Windows IPC

This development adapter provides actual native implementations, with no receiver
thread, RunLoop/Vortex dependency or blocking connection wait. One caller-owned
`hosted_connection` represents either a listening server session or a client.
Each established session uses the public shared-memory transport for two bounded
SPSC lanes and the public core sender for asynchronous RPC. Default publication
signals the peer; explicit batching publishes without a wake syscall and signals
once at the caller's batch boundary. No application payload staging queue or
extra payload copy is introduced by this adapter.

**Finite native macOS and Windows CI execution is now recorded during v0.1.0
publication.** The hosted fixture executes lifecycle, bounded backpressure,
peer failure, reconnection, asynchronous RPC and exact resource restoration.
Windows performs one OS failure-path warmup followed by 16 complete failure
cycles. This is finite runner qualification, not native eight-hour endurance or
physical-device timing acceptance. Historical Wine/Linux surrogate evidence is
retained separately. Native builds retain the explicit development opt-ins
`AETHER_HOSTED_IPC_UNQUALIFIED_PLATFORM=ON` and
`AETHER_SHARED_MEMORY_UNQUALIFIED_PLATFORM=ON`; their names are preserved for
compatibility and do not imply broader platform acceptance. See the
[release scope](../../docs/RELEASE_v0.1.0.md) and exact tagged main-push CI.

## Native mechanisms

| Platform | Establishment and liveness | Shared storage | Wake primitive |
| --- | --- | --- | --- |
| macOS | Nonblocking Unix stream socket; resumable partial handshake and SCM_RIGHTS; EOF | POSIX shm created exclusively, immediately unlinked, then mmap | Existing control socket carries bounded wake bytes; readable by kqueue/poll |
| Windows | Overlapped local named pipe; persistent caller-owned OVERLAPPED; outstanding one-byte read detects closure | Same-user ACL file mapping with unpredictable session name | Two manual-reset native events; SetEvent coalesces wakes |

The POSIX source includes a separately selected real Linux execution path for
its platform-neutral socket/shm state machine. Linux credential and SIGPIPE APIs
are used there; macOS `getpeereid`, `LOCAL_PEERPID` (when available), `SO_NOSIGPIPE`
and Darwin address fields are exercised by native CI. Broader deployment and
endurance remain separate qualification work. The
existing `transports/linux_ipc` eventfd/memfd adapter is unchanged.

The useful native socket/shm and overlapped pipe concepts from the project's
MIT-licensed `src/PlatformMac.cpp` and `src/PlatformWindows.cpp` are acknowledged
in the sources. Those legacy files are unchanged. Their global registries,
blocking paths and background receivers are not dependencies of this adapter.

## Build and installed consumption

Build/install target-platform core and shared-memory packages into a common
prefix. For Darwin/Windows shared memory, explicitly set
`AETHER_SHARED_MEMORY_UNQUALIFIED_PLATFORM=ON` and
`AETHER_SHARED_MEMORY_TESTS=OFF`; Linux process fixtures cannot qualify those
platforms. Then build the adapter on the actual target:

```sh
cmake -S transports/hosted_ipc -B build/hosted-ipc \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/target/package/prefix \
  -DAETHER_HOSTED_IPC_UNQUALIFIED_PLATFORM=ON
cmake --build build/hosted-ipc --config Release --parallel 2
ctest --test-dir build/hosted-ipc -C Release --output-on-failure
cmake --install build/hosted-ipc --config Release --prefix /target/package/prefix
```

A consumer sets the same development opt-in and uses
`find_package(aether_hosted_ipc 0.1 CONFIG REQUIRED)` and `aether::hosted_ipc`.
Installed configs reject mismatched target OSes. Tests in `tests/consumer` link
only installed packages. Windows links system `advapi32` and `bcrypt`. The
implementation requires Windows 8-or-newer API declarations, C++20, and a
compatible shared-memory ABI/compiler/runtime. macOS requires a modern SDK with
`getentropy` and C++20; no minimum deployment version is certified here.

For **Linux POSIX backend testing only**, use
`AETHER_HOSTED_IPC_POSIX_TEST=ON`. That does not select or qualify macOS. The
optional Bash runner takes `AETHER_HOSTED_IPC_PREFIX`, an optional build directory,
and the explicit opt-in environment variables. Cross-compiling requires a real
target toolchain for all packages and does not run native tests automatically.

## Establishment and readiness

`listen(name, {capacity,generation}, policy, deadline_ns)` or
`connect(name, maximum_capacity, policy, deadline_ns)` starts a session. Endpoint
names contain 1–48 ASCII letters/digits/underscore/dot/hyphen. One session owns a
name; use caller-owned objects and distinct names for a bounded multi-session
service. Server storage is allocated only after peer authorization. Capacity is
a power of two in [1,65536], checked before mapping; generations are nonzero.
The caller owns globally suitable generation persistence/reuse rules.

Call `progress(now_ns)` immediately and then on the returned `control()` native
readiness or the caller's absolute monotonic deadline. `control()` returns a
borrowed fd plus read/write interest on POSIX, or an event HANDLE plus signaled
interest on Windows. `wake()` supplies the data/space wake handle after readiness.
POSIX control and wake can be the **same fd**, so deduplicate registrations.
Handles and interests can change between state transitions; re-read them after
progress. A Windows client finding no server or a busy pipe returns pending
with no control handle: schedule a caller retry timer. No `WaitNamedPipe`,
blocking `ConnectNamedPipe`, blocking `GetOverlappedResult`, internal sleep or
internal event loop is used. The caller must keep driving the setup timeout.

Windows native HANDLEs are encoded as `intptr_t`; convert back to HANDLE without
narrowing. Do not close, mutate, independently consume or keep any borrowed handle
registered after close/state replacement. Serialize calls, callbacks, borrowed
senders and teardown externally. The same connection cannot be moved while the
kernel references its operation state. Kernel allocation/page faults are not
hard-real-time operations despite nonblocking peer-I/O behavior.
POSIX sets close-on-exec with `fcntl`; coordinate process-wide fork/exec with
connection creation and descriptor reception to avoid the intervening inheritance
window. Tests fork only after setup descriptors have been marked close-on-exec.

## Publication, wake ordering and shutdown

`send` and the default `sender()` commit directly to the shared lane and then
signal. A full lane rejects without publication or wake. `send_unnotified` and
`sender(hosted_wake::caller_managed)` make no wake syscall. After **any accepted
batch**, including partial acceptance followed by full/error/cancellation, call
`notify_peer` before returning to wait. Never suppress that wake using an earlier
empty/nonempty snapshot: the consumer could drain between observations.

On wake, call `consume_wake` **before** draining messages/retrying blocked sends,
then receive until empty/closed. Windows resets its manual event; POSIX drains a
bounded chunk of wake bytes. Further wake bytes stay readable. Wake saturation
on POSIX means the peer is already readable; it is treated as success. These
kernel wake bytes contain no application messages. The control socket is reused
for this notification rather than adding another payload queue or helper thread.
After a drain batch, signal returned capacity if a producer may be blocked;
a response or next request batch can supply that wake. Receive does not
unconditionally add a syscall per message.

A notification failure cannot undo publication. When `publication==ok`, never
retry that message because `notification` failed. The core sender likewise
returns accepted for committed bytes; `native_error()` latches native failures
for caller recovery. Consuming wakes before drain ensures concurrent publication
is either observed during drain or leaves another readiness indication. Peer
failure between commit and signal is detected through control liveness; perform
a final shared-data drain.

`shutdown_send` marks the producer lane closed after its last message and wakes
the peer. Queued messages drain before `closed`. Control EOF sets `peer_closed`,
disables publication/generation and retains mapping access for final drain.
A killed producer can leave an empty lane rather than graceful `closed`; control
state supplies that distinction. The caller terminates outstanding core RPCs
with `transport_failed()` and retains its own idempotency/ownership policy.
No automatic RPC retry, shared-buffer revocation or ownership recovery is implied.

## Nonblocking cleanup is an explicit lifetime contract

On POSIX, `close()` releases local resources immediately. On Windows, an active
operation first receives `CancelIoEx`. Cancellation is asynchronous: `close()`
returns `pending` until `GetOverlappedResult(..., FALSE)` confirms completion.
Continue to drive `progress()` on the control event until the object is closed.
Even a setup timeout/error can leave the Windows object in `closing` while its
operation is reaped. The original error is returned immediately; inspect state
and finish cleanup before reuse/destruction.

**Destroy only after close completes.** The Windows kernel may still reference
the member OVERLAPPED and handshake buffer. The destructor attempts cleanup but
fails fast if cancellation remains pending; it never silently frees referenced
memory, allocates a hidden lifetime object or performs a blocking wait. This
strict caller obligation is necessary for a bounded, allocation-free native
operation object. There is no guaranteed cancellation latency or detach/leak
fallback. Unregister handles and quiesce all borrowers before closing/reconnecting.

Old senders reject an old generation after reuse. Create new RPC trackers for a
fresh session; the caller must not recycle a generation while stale identities
survive. Close is local cleanup, not acknowledgement that peer work completed.

## Local identity and endpoint ownership

POSIX checks kernel peer UID against effective UID and supplies reported UID/GID
and PID when available. A private owner-only `/tmp/aether-native-<uid>` directory
holds the socket and a persistent per-name lock file. Nonblocking `flock`
serializes endpoint ownership and stale socket recovery after server death.
Existing non-sockets or wrong-owner paths are never removed; live endpoints are
not unlinked. Close removes only its recorded socket inode, then releases the
lock. The private directory and lock files deliberately persist: unlinking a
lock file would permit distinct locks for one endpoint. Deployments should bound
and manage their endpoint-name set; no background janitor is created.

Windows uses a same-user SID-only DACL for the named pipe, mapping and events,
rejects remote pipe clients, obtains peer PID from the pipe, opens that process
for token query and requires equal token-user SIDs. Object names contain a fresh
128-bit system-random nonce; existing objects are rejected. Objects use the
`Local` namespace and require compatible logon-session visibility. There is no
raw numeric remote-handle transfer/reuse race. Resources disappear when native
references/views close, including process death.

Both platforms apply an optional additional policy callback after their same-user
check. This is local identity, not cryptographic authentication, executable
attestation or permission to trust hostile writers. Authorized peers can write
shared metadata/data; POSIX shared memory has no Linux size seals. Cooperative
same-user peers must preserve mapping size/layout/lifetime. Credentials do not
prove application-level authorization, and PID identity is not permanent.

## Qualification and remaining blockers

The process suite performs batched async RPCs, full/insufficient-capacity rejection,
wake-before-drain ordering, graceful shutdown, setup deadlines including a pending
read cancellation, denial policy, over-limit offers, client and server termination,
stale endpoint recovery, reconnect/generation checks and resource-count restoration.
Participants launch independent executables (`fork`/`exec` or `CreateProcess`);
there are no inherited active shared mappings. Local allocation/thread symbol
audits cover adapter archives, not the C runtime, Wine internals or kernel.

Exact commands, source/package hashes and limits are recorded in `evidence/`.
Windows native runs (including MSVC and actual HANDLE/ACL/cancellation behavior)
and macOS SDK build plus native execution remain mandatory. Prepared tests do
not trigger CI or provision remote systems. No dependency repository, legacy
platform file, repository setting, published tag or release was changed.

Primary API references: Apple's [getpeereid](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/getpeereid.3.html),
[shm_open](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/shm_open.2.html)
and [kqueue](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/kqueue.2.html);
Microsoft's [ConnectNamedPipe](https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-connectnamedpipe),
[overlapped completion](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getoverlappedresult)
and [synchronous/overlapped pipe I/O](https://learn.microsoft.com/en-us/windows/win32/ipc/synchronous-and-overlapped-input-and-output).

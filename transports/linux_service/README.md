# Caller-owned Linux multi-client service

`aether::linux_service` composes the public Linux IPC connection/listener and core
RPC APIs. It provides a named listener, bounded caller-owned session slots,
maximum-client policy, peer UID restrictions, synchronous bounded request dispatch,
response retention, partial broadcast accounting and coordinated stop. It creates
no threads, scheduler, hidden event loop or extra message queue. Each slot owns
one connection and one fixed 44-byte prepared response, retained only when that
connection's native shared lane cannot accept it. A handler is never rerun merely
to retry publishing its prepared result.

The caller supplies exclusive `service_slot` storage, immutable contract lists,
handler/context, max clients, channel capacity and handshake timeout. These must
outlive the service. Every access, including callback execution and native device
activity, is externally serialized. Callbacks must be bounded, nonthrowing,
nonreentrant and must not retain borrowed input/output views. Native connection
setup allocates kernel mapping/socket/event resources; this is not a claim that
Linux connection establishment performs no allocation.

## Routing and request semantics

RPC and notification contracts are **caller-configured disjoint lists** of nonzero
full-width uint32 identities. Duplicate or overlapping routes reject construction.
No high-bit namespace is stolen; generated service/event IDs remain usable. Clients
use the same configured notification list to demultiplex received messages before
passing RPC replies to `rpc_tracker::accept_response`. Broadcast payloads are raw
bytes (up to 64); requests/responses retain the public core 16/20-byte prefixes and
48/44-byte application capacities. This native composition is not the ATHR byte
stream envelope, nor the old native-layout IPC protocol.

RPC frames must decode with a nonzero request identity and the current connection
generation. Malformed frames and requests on notification routes are consumed and
counted without invoking the handler. An unknown RPC route receives remote status
`0x80000001`; handler failure, oversized output or application status above
`0x7fffffff` receives `0x80000002`, with empty response data. Otherwise the handler's
application status and produced bytes become the one retained response. The caller
must never write beyond supplied scratch capacity. Independent retransmitted
requests may execute independently; this service does not provide durable
exactly-once execution or remote cancellation.

## Caller progress and readiness

1. `start(name, first_generation)` opens the abstract Unix listener. Session
   generations advance monotonically, including failed handshakes that already
   exposed a generation. A restart must start above every generation previously
   accepted by that service object. Global generation persistence across object or
   process replacement is the platform's responsibility; exhaustion stops accepts.
2. Register `listener_handle()` and each active `session(index)` control/wake handle
   with the caller's existing poll/epoll integration. Re-read handles/interests
   after progress; they are borrowed and may change or close. There is no internal
   wait. A caller timer must drive handshake/stop deadlines even without I/O events.
3. `progress(now_ns, session_budget, request_budget)` performs at most one accept
   attempt, visits at most the smaller of slot count/session budget in rotating
   order, and consumes at most request budget frames. A full maintenance scan still
   advances the next starting slot, so a smaller request budget cannot permanently
   favor the first ready client. Pending prepared responses
   get priority over receiving another request in that slot. Notifications are
   cleared before receiving; freed request capacity explicitly wakes the peer.
   Client consumers likewise call `notify_peer()` after freeing response space.
   Partially processed ready sessions must be rescheduled by the caller; do not
   wait for a new edge after exhausting a budget with unread messages remaining.
4. The clock is caller-supplied monotonic nanoseconds. Regressing time or overflowing
   a handshake deadline rejects. Each operation scans only fixed configured storage;
   route validation is quadratic once at construction, progress route lookup is
   linear in configured route counts. No storage grows with connected clients.

`set_max_clients` accepts 1 through slot capacity. Lowering it does not evict existing
clients; further accepts pause until below the limit. Excess connections remain in
bounded OS listen backlog or reach their client deadline. UID filtering adds a
restriction to Linux IPC's mandatory same-effective-UID policy; it cannot authorize
a different UID that the underlying transport disallows. An additional native
peer-policy callback may further restrict PID/UID/GID.

## Broadcast and shutdown

`broadcast(contract, payload, results)` requires one result slot per session slot.
Payload, results, route lists and service storage must be disjoint and remain live.
Argument/result-capacity rejection occurs before any send or result mutation.
Only ready sessions match. Each matching session receives one direct send attempt;
a retained RPC response takes precedence and reports `full`. Successful publication
is counted even if its later wake fails; do not retry an already accepted message
because notification status differs. The result reports matched/delivered/rejected
and per-session native publication/wake status. A slow/full peer does not prevent
successful delivery to others, and there is no hidden notification retry queue.

`stop(now, deadline)` closes the listener and stops **new handler dispatch**.
Already prepared responses retain retry state; once published, producer shutdown
allows accepted output to drain. Peers should drain until `closed`, then close their
control connection. Continue progress until `stopped()`. A deadline forces remaining
sessions closed; unread input is not dispatched and pending prepared responses are
counted abandoned. Published output is accepted, not acknowledged delivery: forced
close can discard data even when `responses_abandoned` is zero. Destruction also
closes resources and does not perform a hidden drain/wait. Callers must first remove
native event registrations and quiesce borrowed handles. The `responses_sent`
counter means committed publications; `requests` counts handler invocations,
`unknown_contract` includes rejected routes or explicit handler rejection, and
backpressure counts retry attempts rather than unique requests.

## Build, install and tests

```sh
cmake -S transports/linux_service -B /tmp/aether-linux-service \
  -DAETHER_SOURCE_ROOT="$PWD" -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-linux-service -j2
ctest --test-dir /tmp/aether-linux-service --output-on-failure
cmake --install /tmp/aether-linux-service --prefix /tmp/aether-service-sdk
```

An enclosing build can supply `aether::linux_ipc`; otherwise omit the source root
and use installed packages through `CMAKE_PREFIX_PATH`. Installed consumers use
`find_package(aether_linux_service 0.1 CONFIG REQUIRED)` / `aether::linux_service`.
The separate consumer fixture links only exported package targets.

The bounded native fixture execs two independent client processes. It validates
max-client gating, full-width routing IDs, full response-lane retention with one
handler execution, slow/full subscriber partial broadcasts, payload/status checks,
disconnect, graceful stop, deadline force-close, generation reuse rejection and UID
rejection. Native Unix sockets must be permitted by the test environment. This is
Linux composition evidence, not macOS/Windows service qualification, a retained
legacy C ABI, or arbitrary concurrent callback safety.

Development validation passed strict GCC 11.4 native execution, Clang 20.1
ASan/UBSan native execution and the extracted installed-target consumer fixture.
The final fixture also stops while a prepared response is blocked behind a full
lane, then drains both replies without rerunning either handler. Logs and tested
binary hashes are preserved in `evidence/development-*`; these are finite,
unpinned development observations, not endurance results. The library's undefined
symbol inventory is included to make its direct dependencies reviewable; it does
not prove the complete Linux process is allocation-free. Repeated stop calls may
shorten but never extend an already established drain deadline.

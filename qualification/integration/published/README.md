# Published-package host integration

> Historical reproduction fixture: original package versions and accommodations
> remain intentionally unchanged. Use the current corrected-package fixture at
> `qualification/integration/current/` for new integration verification.


This finite Linux x86-64 qualification consumes **downloaded published assets**:
Aether v0.1.0, Aeolus v0.1.0, and Ouroboros v1.0.0. It is independent of the older
`../aeolus` development fixture and its unpublished dependency package.

`discovery/` records release metadata and the Ouroboros tag/header comparison.
Aether and Aeolus supply matching publisher SHA-256 lists. Ouroboros supplies a
header-only archive with no checksum manifest, CMake config or BUILD_COMMIT. Its
SPSC header is compared byte-for-byte with the immutable release-tag commit;
its downloaded archive SHA-256 and GitHub asset identity are recorded separately.
This is not an assertion that Ouroboros supplied a signed checksum certification.

## Run

Download the selected release assets into separate `aether/`, `aeolus/` and
`ouroboros/` directories. Include Aether's `SHA256SUMS` and Aeolus's
`SHA256SUMS.txt`. The exact filenames and required hashes are pinned in `run.py`.

```sh
nice -n 10 python3 qualification/integration/published/run.py \
  --assets /path/to/published-assets --output /tmp/new-private-host-run
```

The runner extracts each SDK independently, snapshots/hashes the fixture, resolves
only installed CMake packages and compiles strict C++20 with exceptions/RTTI off.
Ouroboros's public installed header path is explicit; no repository fallback or
replacement implementation is used. Source and binary hashes, compiler/build
commands, platform/affinity/load, raw JSON, process resource counters and logs are
retained. Every process asserts `TracerPid: 0` and one application thread. Each
invocation has a finite process-group watchdog; no probe, UART or device access is
performed. Assertions remain active in Release.

## Combined six-process DAQ and control RPC

`daq.cpp` runs acquisition, publisher, DSP, storage, network and diagnostic as six
actual single-threaded Linux processes. A shared anonymous mapping is constructed
before fork; all protocol descriptors contain indices/offsets/generations, never
pointers. Processes inherit the same Linux ABI and mapping. This is a trusted
same-user process group, not independently authenticated tenants or memory-access
isolation. No transport engine or dependency source is modified.

The acquisition process generates 240 deterministic 4 KiB blocks at real 25 ms
absolute monotonic deadlines: a modeled input rate of 160 KiB/s for approximately
six seconds. Every accepted block is checked byte-for-byte by its subscriber.
A 128-slot payload pool is reused only after the producer reference and every
consumer lease have been retired. The ownership ledger lives only in the publisher;
remote consumers acknowledge completed access through their own bounded channels.
Authorization checks owner/borrower identity, registered slot and slice bounds.
This is fixture identity mapping, not a security credential mechanism.

Aether's public publisher fans out 40-byte descriptors independently to four
subscriptions. Storage has capacity 64 and starts with a 2.5-second modeled stall;
the other subscribers have capacity four. Full storage deliveries are explicitly
rejected, without blocking the three fast subscribers. There is no shared payload
staging queue. Payload bytes are written once by acquisition and read directly by
consumers; publication copies descriptors only. All accepted leases, rejected
rollbacks, producer references and 240 reclaims must balance exactly at shutdown.
Producer-owned unsubscribe occurs only after the consumer closes its acknowledgment
lane and promises never to read the publication lane again.

The acquisition process also submits 16 asynchronous control RPCs to the publisher
using the actual `rpc_tracker` and `shared_channel` sender adapter. Application
payloads are four bytes, pending capacity four, request capacity four, response
capacity one. Initial response draining is held until the acquisition start
deadline (100 ms), forcing response-output-full. The server retains one result and
retries publication; the test requires exactly 16 handler executions and 16
collected replies despite actual full rejections. It neither reruns a handler nor
adds a result queue. The separate RPC test below uses 32-byte application payloads;
these workloads are not treated as equal-payload performance comparisons.

Three rotating repetitions cover four configurations of the same workload:

| Mode | Descriptor ingress | Waiting/progress |
|---|---|---|
| Aether | Aether capacity-four shared channel | native poll/absolute deadlines |
| Aether + Aeolus | Aether capacity-four shared channel | installed Aeolus epoll/executor |
| Aether + Ouroboros | installed Ouroboros SPSC capacity-four ring | native poll/absolute deadlines |
| All three | installed Ouroboros SPSC capacity-four ring | installed Aeolus epoll/executor |

The acquisition ingress is a genuine upstream stage, not a second queue bridging
an existing Aether queue. Both alternatives carry the same eight-byte descriptor.
Ouroboros is used through its actual bulk/push/pop public header; the fixture does
not claim per-item zero-copy reservation or portable interprocess C++ atomics.
Lock-free atomics and this particular Linux shared mapping are checked. The
inactive alternative's storage remains allocated in all modes for equal topology;
this is not an optimized minimal footprint comparison. All modes link the same
binary, which contains Aeolus, while native mode does not initialize its reactor.

Each process waits on one native eventfd. Peer notifications are batched once per
peer per progress activation. A capacity-wait flag plus recheck avoids unconditional
capacity wakes on the acquisition and lease-acknowledgment lanes. Full delivery is
an explicit rejection, not a hidden retry policy. Aeolus has four source slots,
zero deferred-work slots, one timer and one fd watch per process. Processing is
bounded to four acquisitions/acknowledgments per lane and two deliveries/RPC
requests per activation, with at most four executor dispatches per run_once.
Continuations are coalesced notifications. One-shots track the nearest real
acquisition, stall-resume, RPC-expiry or watchdog deadline; there is no polling
heartbeat or receiver thread.

## Independent native IPC RPC lifecycle

`rpc.cpp` adapts the earlier fixture to the published packages and adds an explicit
100 ms response-drain hold. It uses actual `ipc_connection` Unix rendezvous,
memfd/shared lanes and native peer wakes across fork/exec processes. Each mode
must produce 128 terminal outcomes: 112 responses, eight local cancellations and
eight deadline expiries. Eight eventual cancelled responses are classified. Server
output-full retry must occur, while exactly 128 requests are decoded once and 120
responses are published. Each client also records a 25 ms idle probe with one
deadline callback, zero source callbacks and one wait. Descriptor census must
return to its initial count. Both native and Aeolus modes run three times.

## Accounting and limits

Raw per-process counters include actual native wake attempts, timer/source
callbacks, bounded dispatch, voluntary/involuntary context switches, RSS, CPU time
(for DAQ), frame/descriptor byte counts and final ownership counts. Counts and
scheduling differences are observations, **not overhead superiority claims**.
Source-derived copy totals count both shared send and receive. DAQ descriptor
movement is 40 bytes per delivery in each direction, acknowledgments use the
reported native POD size (24 bytes on this ABI), acquisition descriptors eight
bytes each direction, and four-byte control RPC frames 20/24 bytes. Aether RPC
local framing, completion and collection add copies separately. For the combined
DAQ control RPC, those are 192 bytes at the client plus four bytes per response
encoding attempt at the server (including output-full retries). Native acknowledgment
decoding adds 24 local bytes per delivery on this ABI. The Aether acquisition
consumer decodes its eight-byte descriptor locally; Ouroboros pops directly into
that object. These local operations are separate from the raw shared-movement counters. Payload generation
and validation, metadata, zero initialization, kernel control exchanges, cache
traffic and internal Aeolus wake syscalls are not hardware-byte measurements.

The bounded workload is not new endurance, target hardware, cross-architecture
wire compatibility, crash/restart recovery, credentials isolation, thread-race
qualification, or a production DAQ application. Storage drains in bounded batches
after its stall rather than simulating a device's sustained write bandwidth.
Response-full is required and verified; acknowledgment/acquisition-full branches
are reported separately and are not claimed exercised when their counters are
zero. No failure injection qualifies dependency EINTR timeout retry or ignored
wake-write failure paths. Published assets remain unchanged; nothing is published
and the standalone Aether release remains independently usable.

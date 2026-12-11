# Finite two-process IPC measurements

This standalone Linux harness measures three **64-byte, one-outstanding** echo
exchanges with identical application payload generation, validation, timestamps,
warmup and measured sample counts:

* Public Aether `shared_channel` (capacity 1 per direction) with blocking native
  eventfd notification/read per publication.
* A minimal direct shared-memory slot per direction with lock-free uint32
  release/acquire ownership and the same eventfd path. It has no generation,
  contract, size or lifecycle API and is not feature-equivalent to Aether.
* Native Unix-domain `SOCK_SEQPACKET` using one 64-byte send/receive in each
  direction, without an extra eventfd or application staging queue.

A fourth, separately labelled case executes actual public `rpc_tracker::submit`,
`decode_request`, `send_response`, `accept_response` and `take` over Aether shared
channels and native eventfd wakeups. Its application request/response payload is
**32 bytes**, local frames are **48/52 bytes**, and caller-owned pending capacity
and outstanding window default to 8 (configurable 1–64). Shared lane capacity is
the smallest supported power of two accommodating that window. The caller submits
a bounded burst and collects all responses before submitting another burst. This
exercises asynchronous lifecycle storage; there is no executor/background thread.
Do not present its throughput or completion latency as a same-payload comparison
with the 64-byte one-outstanding transport cases.

## Running

Use the exact-provenance aggregate Linux SDK from the local packaging workflow:

```sh
python3 benchmarks/ipc/run.py \
  --sdk /path/to/aether-linux-ipc-sdk-...-linux-x86_64.tar.gz \
  --out /tmp/ipc-measurements --samples 10000 --warmup 1000 --repetitions 3
```

The output directory must be empty. The SDK is extracted, checked for matching
native architecture/platform and full source commit, and consumed through public
installed CMake targets. No library source in the working checkout is linked.
The harness source must match committed HEAD; `--development` explicitly permits
an uncommitted functional-check build and marks the result as development-only.
All source and binary hashes, SDK archive SHA-256 and manifest are retained.

Run without a tracer and with permission for local Unix sockets. Both benchmark
processes reject a nonzero `/proc/self/status` `TracerPid`. Traced/sandboxed timing
must not be substituted as primary evidence. No strace/perf run is used by the
runner. No network connection, external dependency download, elevated scheduling
policy, CI dispatch or publication occurs.

Processes lower their nice priority by 10 (capped at 19). Each process has a
60-second fail-stop alarm; the runner bounds each invocation, kills the process
group on timeout, and accepts at most 100,000 warmup/measured samples and five
repetitions. Defaults are finite short runs, not a soak. Failed byte validation,
missing samples, transport errors, missing libraries or unavailable requested
CPUs fail the run rather than silently reducing the test.

Affinity defaults to unpinned within the inherited allowed CPU set. To request
specific allowed CPUs use `--parent-cpu N --child-cpu M`; failures are explicit.
Requested affinity, actual masks and observed per-sample CPUs are retained. The
host is not isolated, frequency is not fixed, and other workloads/interrupts may
interfere. A governor/load snapshot does not prove stable frequency or idle CPUs.
Neither pinned nor unpinned results should be generalized beyond the recorded
host/scheduling configuration.

## Measurement boundaries

All transports are established before timing. `fork` creates two actual processes
with inherited pre-established shared mappings/eventfds or a socketpair. Setup,
service discovery, authorization, handle transfer, connection teardown and native
`ipc_connection` control-state-machine costs are **not** measured. The Aether
transport case is specifically shared_channel plus direct native eventfd calls,
not an end-to-end native connection API benchmark.

`CLOCK_MONOTONIC_RAW` is the common kernel clock domain for both processes on this
host. Every payload contains sequence and send timestamp plus deterministic data.
The child validates the entire sequence/data and echoes the original bytes; the
parent compares every returned byte including the timestamp. The clock stamp is
taken just before writing the timestamp field and starting publication. Therefore
latency includes that final timestamp store; payload preparation otherwise occurs
before the per-message send stamp.

* **One-way receive latency:** full receive-copy completion at the child minus
  parent send stamp, before child byte validation. RPC stamps immediately after
  transport receive and before request decoding.
* **Reply one-way receive latency:** parent full transport receive-copy completion
  minus child reply-publication stamp, after server validation and before response
  encoding/publication. It excludes parent RPC acceptance/collection.
* **RTT:** parent full response receive-copy completion minus its send stamp,
  before its final byte comparison. Server validation and echo publication are
  included.
* **RPC completion latency:** parent successful response acceptance and `take`
  completion minus the original submit stamp, before final byte comparison.
* **Throughput:** measured exchanges divided by the complete measured-phase wall
  interval, including payload preparation, validation, sampling bookkeeping and
  caller batch work. Bidirectional application-byte throughput counts request and
  response application bytes; it is not wire/kernel bandwidth.

Warmup is completed and drained before measured samples. Results report each run
separately; run order rotates deterministically to avoid always assigning a mode
the first-run position. No outliers are discarded or pooled to imply stability.
Raw CSV contains every measured sequence's send/receive/reply-send/response-receive/completion stamps,
forward/reply one-way and RTT-or-completion values and observed parent/child CPUs. Quantiles use
nearest-rank p50/p95/p99/max. Instrumentation itself adds overhead: timestamps,
shared sample-array cache traffic and CPU queries are present in all transport
cases. The result is not a claim of uninstrumented transport-only latency.

## Resource and copy inventory

Per-process `getrusage` snapshots bracket only the measured phase and report user/
system CPU deltas, voluntary/involuntary context switches and fault deltas.
`ru_maxrss` is a process-lifetime high-water mark (KiB on Linux), not a current RSS,
private-memory or kernel-memory measurement. Shared transport/sample allocation
sizes and pending/request scratch storage are reported separately. Page rounding,
compiler stack frames, executable pages and kernel objects are not all represented
by requested buffer sizes. Socket send/receive buffer configuration is recorded;
configured buffer limits are not measured occupied kernel memory.

Data-path eventfd read/write and socket send/recv **call attempts** are counted in
the harness, including separately counted EINTR retries. Setup/barrier/resource
queries/file I/O are outside this inventory. Eventfd writes are notifications,
not a measured count of scheduler wakeups; a running receiver may not sleep, and
RPC eventfd reads can coalesce publication credits. The direct-slot and Aether
transport paths use the same eventfd operations. With no interruption, the
one-outstanding shared cases perform two eventfd writes and two reads per exchange;
the socket case performs two sends and two receives, with no additional wake API.

Source-derived logical payload copy inventory, **not measured memory bus traffic**:

| Case | Shared payload copies per exchange | Other payload movement |
|---|---:|---|
| Aether/direct 64-byte | 4 × 64 = 256 bytes | No separate local staging queue |
| SEQPACKET 64-byte | 0 application shared-slot copies | 256 bytes cross user/kernel API boundaries; internal kernel copies are unmeasured |
| Aether RPC 32-byte | 2 × 48 + 2 × 52 = 200 bytes | 128 additional bytes for request/response framing and pending-result copy/collection |

Metadata stores, zero initialization, validation reads and sample storage are
excluded from those logical payload totals. Per-run byte counters independently
check transmitted/received frame volumes against the requested sample count.
No allocation-free benchmark harness claim is made: sample mappings and bounded
RPC pending storage are established before timing, while application/transport
libraries retain their own documented allocation contracts.

`environment.json`, `results.json`, raw CSV/JSON/log files, CMake compile commands
and `SHA256SUMS` form the evidence. Interpret differences with scheduling noise,
feature differences and configuration limits above. This harness makes no
superiority claim and does not qualify physical devices, RTOS behavior, network
transports, an eight-hour DAQ run, or release eligibility.

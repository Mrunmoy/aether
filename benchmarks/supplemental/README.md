# Finite supplemental measurements

This harness measures payload-free ThreadX readiness and shared-buffer fan-out
using the independently installed Linux SDK at
`0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`. It does not change the frozen runtime,
its build flags, or an endurance workload. Fixture implementation is not execution
evidence. Run only after committing/reviewing this harness; preserve that exact
harness SHA separately from the runtime SHA.

```sh
python3 benchmarks/supplemental/run.py \
  --revision "$(git rev-parse HEAD)" \
  --sdk /tmp/aether-sdk-0e9a80a-all-run1/aether-linux-ipc-sdk-v2.0.0-0e9a80afe4c8-linux-x86_64.tar.gz \
  --out /tmp/aether-supplemental-committed \
  --concurrency-disclosure 'Five frozen 4837ebb endurance campaigns are running concurrently; contended-host observations only'
```

Use an accurate concurrency disclosure for the actual run. The runner sets nice
19 for itself and children, uses one compilation job, retains the existing Release
configuration, and bounds every subprocess. It archives only the selected committed
harness and committed ThreadX `4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae`; dependency
working trees are never consumed or changed. The kernel archive uses the same
source closure as `benchmarks/rtos/run.sh` (root CMake, common, Linux GNU port,
FreeRTOS compatibility CMake support and license); unrelated test-tree symlinks
are not extracted. The tar extraction data-safety filter remains enabled. CMake requires installed core/shared
packages. No Aether runtime sources are present in the extracted harness.

Three repetitions each use 32 warmups and 256 measured samples per mode. ThreadX
rotates its four modes in a seeded shuffled order each round; the fan-out fixture
rotates the order of its four configurations between repetitions. Pacing is outside
timed intervals. The output preserves absolute individual timestamps, clock-pair
samples, all raw logs, nearest-rank quantiles derived by the verifier, SDK/kernel/
harness/binary hashes, installed archive hashes, tool versions, environment and
load snapshots. No outliers are removed and clock overhead is not subtracted.
Each fan-out parent/consumer and both ThreadX measurement tasks read their own
`/proc/thread-self/status` before and after the sample loop; ThreadX also checks
its initial main thread. Missing/nonzero `TracerPid` fails closed. Observed values
are recorded and verified as zero (unused consumer entries are -1). These
out-of-interval snapshots do not detect attachment followed by detachment entirely
between checks; never attach tracing/profiling tools during a run.

## Payload-free readiness boundary

`../rtos/main.cpp` keeps its original four-mode fixture and adds forward/reply
one-way observations. Only `native_semaphore` and `aether_endpoint` are reported as
payload-free readiness. Both sender timestamps occur immediately before the wake
operation, while holding the same native mutex. Both receiver timestamps occur
immediately after successful `tx_semaphore_get`, before mutex reacquisition,
endpoint acknowledgement, or validation. Thus the endpoint interval includes its
public notify validation/callback; the direct semaphore path has narrower semantics.
Both include native scheduler/wake delay. Endpoint acknowledgement remains explicit.
A reply uses the same matched boundary in the other direction; it is not half of
an RTT estimate. Absolute timestamps use host `CLOCK_MONOTONIC_RAW` in one process.

The host simulator has its own scheduler/timer/interrupt machinery and native
pthread stacks. Aether creates no receiver threads. Reported thread nice values
verify the requested scheduling niceness. Existing RTT columns remain, but new
clock reads add instrumentation: do not reinterpret the historical RTT evidence
as measurements of this instrumented binary. This is actual ThreadX Linux GNU
simulation, not physical Cortex-M timing or stack high-water evidence.

## Shared-buffer fan-out boundary

`fanout.cpp` forks either one or four persistent consumers. One producer fills a
single immutable 4096-byte shared payload. Each consumer has one capacity-one
descriptor lane, one request eventfd, one ACK eventfd, and one fixed ACK record.
No extra worker/receiver threads, payload staging queues, or per-message heap
allocations are introduced by this fixture. Setup and report I/O are outside timing.

* Aether uses the real shared-channel publication adapter, `publisher`, bounded
  ownership ledger (one resource, eight lease entries), and consumer
  `decode_publication`. The producer creates a lease per consumer, drops its own
  reference, and releases each borrowed lease only after that process reports all
  payload reads completed. One final reclaim callback is checked per block.
* The native baseline writes the same 40-byte descriptor to a release/acquire
  atomic single slot, uses a trusted parent-local integer reference count, and
  uses the same descriptor decoder, payload validation, wake and ACK protocol.
  It omits Aether generation/authorization/lifecycle checks, bounded lease-table
  bookkeeping, cleanup recovery and reclaim retry. It is a narrower queue/control
  baseline, not a replacement implementation of Aether ownership or an entirely
  Aether-free process.

`publish_ns` brackets only fan-out publication (plus the same fixture success
assertions), excluding payload preparation, resource registration, diagnostic
count scans, producer release, notifications and consumer work. `completion_ns`
ends after the last lease/reference release; it includes those diagnostics,
producer retirement, native wakes, checksum/byte validation, ACK processing and
reclamation. The intermediate `notified_ns` is after the last request write;
consumers may finish before it. Each consumer's `read*_ns` ends its payload access.
One outstanding block ensures no resource reuse before every consumer is quiescent.
This measures the complete fixture protocol, not isolated hardware memory latency.

A separate single full-subscriber probe runs after `waitpid` confirms every
consumer has exited. It fills all lanes, drains all except subscriber zero,
and attempts another fan-out. Exactly one rejection and N-1 deliveries are
required; Aether rolls back the rejected lease. All accepted leases are drained
and retired before unsubscribe. The native probe checks only equivalent slot
backpressure. Its one timing is reported separately, never merged with normal
latency distributions or treated as a statistically sampled slow-consumer workload.

## Footprint, copies and accounting

The same installed headers produce actual `sizeof` values for channels/slots,
endpoints, RPC tracker/entries, publisher/subscription entries, ownership ledger/
entries and shared-channel views. `aether_queue_region_bytes` is the queried total
for N capacity-one shared regions, not native active queue storage. Native slot
logical storage is a lock-free uint32 atomic plus 40 descriptor bytes; `sizeof(lane)`
includes alignment, unused comparison storage and ACK metadata. `mapping_bytes`
is the actual C++ shared object extent; OS page-rounded mappings/RSS can be larger.
Both paths intentionally reserve the same combined mapping and fixed maximum
local storage, so neither mapping size nor RSS is an active-path minimum.

Local runtime storage is four channel views, one ledger, one resource entry,
eight lease entries, one publisher, four subscription entries and four result/
handle records; inactive native-path objects are still reserved for a matched
fixture. Sample storage is 256 observations plus 128 clock-pair uint64 values,
outside runtime storage. ThreadX reports its own native control/stack/reservation
inventory. These are host ABI observations, not portable ABI constants, linked
library size minima, heap peaks, or measured stack high-water marks. Binary `size`
logs include fixture/kernel/instrumentation and runtime code.

Logical payload transport copies are zero in both fan-out paths: 4096 bytes are
initialized once before timing, then read by each consumer. Each descriptor is
serialized to 40 bytes and copied to/from its shared lane (80*N logical shared
boundary bytes per block); ACK metadata and descriptor decoding add control
reads/writes. Native serialization writes its shared slot directly, whereas
Aether serializes into a local frame before shared-channel publication. These
copy counts are source-derived logical operations, not memory-bus counters.
Verified successful eventfd operations per measured block are 2*N writes and
2*N reads across all processes, excluding EINTR retries; no count of scheduler
context switches is inferred from them. Peak references N+1 and final references
zero are checked against live ledger snapshots or the manual baseline count.

Busy-host scheduling, caches, process scheduling and the extra clocks influence
these finite distributions. No performance superiority, quiet-host ranking,
physical timing, integrated Aeolus/Ouroboros acceptance, or endurance completion
claim follows from this harness.

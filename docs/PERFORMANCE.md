# Candidate measurements and historical samples

Finite host IPC and ThreadX measurements use the frozen `4837ebb` harness;
older inline/object-size samples remain explicitly historical. None establishes
integrated release acceptance, completed endurance or physical MCU timing.
Raw samples and limits are retained for each case.
Do not compare unlike payloads, queue depths or measurement boundaries.

## Historical inline transfer sample

Revision `71e756b07f0b010fd58df6699e859ff4d5f8e136`, GCC 11.4 Release, Linux x86-64,
Intel i7-8700K. Both workloads transfer 64 bytes through the same harness. The
channel uses capacity one and performs send plus receive; the direct baseline
copies once without lifecycle/backpressure semantics. There is no worker thread.

| Workload | P50 ns/op | P95 | P99 | Maximum |
|---|---:|---:|---:|---:|
| Direct copy | 5.16 | 5.17 | 5.19 | 5.91 |
| Channel send/receive cycle | 34.56 | 35.12 | 58.78 | 273.19 |

These are percentiles of **64-operation batch averages**, not individual-message
latency percentiles. CPU affinity, frequency and competing load were uncontrolled.
The communication implementation performs one copy for direct transfer and two
for the channel cycle; those counts are code-derived, not hardware-traced.
No comparison with another IPC system is implied.

The [methodology](../core/examples/benchmark/README.md),
[raw CSV](evidence/inline-benchmark-2026-12-10.csv) and
[build/host metadata](evidence/inline-benchmark-2026-12-10.txt) preserve the sample.

## Observed object sizes

Historical GCC11 x86-64 ABI measurements from the inline sample; padding and
pointer sizes differ on other targets. The subscription entry subsequently grew
to 104 bytes for transport-neutral publication. These historical sizes must not
be presented as a complete current working-set measurement.

| Object | Bytes |
|---|---:|
| Local channel | 56 |
| Caller-owned inline slot | 80 |
| Endpoint entry / registry | 24 / 40 |
| Pending RPC entry / tracker | 104 / 72 |
| Subscription entry | 64 |
| Ownership resource / lease entry | 40 / 56 |
| Shared region, capacity one | 328 |
| Shared region, capacity sixteen | 1,408 |

For example, a capacity-one local channel occupies 136 bytes for the channel
object and its slot, excluding caller payload/output buffers. Shared-region sizes
include region metadata and slots, but exclude process-local views and native
mapping/notification objects. None of these sizes is a portable wire ABI.

The initial Cortex-M0 channel/wire smoke image had 1,840 bytes of text and no
data/BSS. Its compiler-helper dependencies and linker assumptions are recorded
with the firmware example. This is not the code size of every module or a complete
RTOS application, and QEMU execution supplies no physical MCU timing evidence.

## Two-process native IPC

The [host harness](../benchmarks/ipc/README.md) compares matched 64-byte,
one-outstanding Aether shared-channel/eventfd, direct-slot/eventfd and native
Unix SEQPACKET exchanges. A separate 32-byte asynchronous RPC case has a window
of eight. Twelve untraced runs each used 1,000 warmups and 10,000 checked exchanges;
source and independently installed SDK commits are recorded separately.

The [final finite evidence](../benchmarks/ipc/evidence/final-4837ebb-summary.md)
uses harness `4837ebb22b55e2f71282a32a65f57d23179eef22` and independently installed
Linux SDK `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`. It retains 120,000 individual
samples, forward/reply one-way and RTT/completion distributions, throughput,
process CPU/RSS, affinity, syscall counts, context switches and source-derived
copy accounting. Across three rotating repetitions, RTT p50 ranges were
6.116–6.227 us (Aether), 6.057–6.476 us (direct slot) and 8.487–8.725 us (SEQPACKET).
The separately configured RPC completion p50 range was 5.783–8.445 us. The host
was busy and unpinned with uncontrolled frequency and substantial tail variation;
these observations do not establish a general performance ranking. Setup and
teardown were excluded. Earlier measurements remain in the
[historical evidence index](../benchmarks/ipc/evidence/README.md).

```sh
tools/build.sh benchmark ipc --sdk /path/to/linux-ipc-sdk.tar.gz --out /tmp/ipc-samples
```

## Actual RTOS simulator comparison

The [ThreadX harness](../benchmarks/rtos/README.md) uses the actual pinned Linux
simulator kernel with persistent tasks and matched waits. Native queue versus
Aether channel uses a 32-byte payload; native semaphore versus Aether endpoint is
payload-free. The [final frozen run](../benchmarks/rtos/evidence/frozen-4837ebb/README.md)
at `4837ebb` verified all 2,512 samples: 500 per mode plus 512 clock pairs.
Medians were approximately 101–102 us while maximum delays reached 2.96–5.97 ms.
Queue-plus-storage footprint was 272 bytes for each implementation; endpoint
state was 88 bytes. Both pthreads used SCHED_OTHER and reserved 8 MiB host stacks;
actual stack high-water was unsupported. Peak RSS was 3,328 KiB. Scoped wrappers
recorded zero allocator references during measured intervals only, not across the
whole process. These results do not establish a winner or predict MCU timing.

```sh
THREADX_REPO=/path/to/read-only/threadx tools/build.sh benchmark threadx --revision COMMIT --samples 500
```

## Generated firmware stack observation

The generated Cortex-M0 C99 firmware uses a reset-time sentinel before any C frame
and scans the unused stack after the workload. With float and bounded-text codecs,
the recorded QEMU image used 12,640 text bytes and overwrote 1,312 of 8,192 reserved
stack bytes. Data/BSS being zero does not mean zero RAM usage. The overwritten-byte
measurement includes sampler overhead and is a lower bound, not a worst-case stack
proof. Interrupts were disabled; no physical-device timing or ISR stack bound is
claimed. See the retained [candidate embedded evidence](../qualification/evidence/0e9a80a-embedded/RESULT.md)
for the actual `0e9a80a` run and its source/tool identity. All
[five separate eight-hour campaigns](../qualification/evidence/4837ebb-endurance/README.md)
have passed; their endurance evidence is separate from the finite measurements above.


## Supplemental one-way notification and fan-out measurements

[Supplemental evidence](../benchmarks/supplemental/evidence/2fa5ea9/README.md)
uses exact harness `2fa5ea9ac3389aa9163023a3cda503f08e3abe9e` and the independently
installed `0e9a80a` Linux SDK. It adds direct send-to-wait-return timestamps for
payload-free ThreadX notification, rather than estimating one-way latency from
round trips. Three repetitions each contain 256 samples per mode after 32 warmups.
The Aether forward medians range 29.696–31.498 microseconds; the matched native
semaphore medians range 28.860–30.397 microseconds. Both include simulator scheduling.

Twelve separate fan-out runs contain 3,072 measured blocks, each with a shared
4 KiB payload and one or four persistent consumer processes. Aether publication
medians range 0.391–0.428 microseconds for one consumer and 0.722–0.807 for four.
Full completion/reclamation medians range 17.656–18.317 and 28.680–36.725
microseconds respectively. Publication excludes notifications, payload validation
and retirement; completion includes them. The native control baseline omits
Aether's ownership/lifecycle semantics, so numeric differences do not establish
relative superiority. Raw individual observations, p95/p99/max, clock overhead,
source-derived copy counts, reference accounting and separate full-lane rejection
probes are preserved. All observed tracer IDs were zero.

These measurements ran at nice 19 while five endurance campaigns ran concurrently.
Scheduling tails reached milliseconds; they are contended-host observations. No
physical MCU timing or completed endurance is implied. Runtime inputs were unchanged.

Current installed x86_64 object sizes supersede the historical footprint table
above for this ABI: channel/slot 56/80 bytes, endpoint registry/entry 40/24, RPC
tracker/pending entry 72/104, publisher/subscription entry 32/104, ownership
ledger/resource/lease 56/40/56, and shared-channel view/capacity-one region 24/328.
Backing payload, alignment, fixed fixture metadata, measurement storage and host
thread stack reservations are itemized separately in the evidence; these values
are not portable ABI constants or minimum process-memory requirements.

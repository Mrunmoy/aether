# Development measurements

These measurements cover the initial same-context inline channel only. They are
not final release benchmarks. Native IPC, notification, RPC, RTOS, fan-out,
context-switch, stack-high-water and sustained-throughput measurements remain.

## Inline transfer sample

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

GCC11 x86-64 ABI measurements; padding and pointer sizes differ on other targets.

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

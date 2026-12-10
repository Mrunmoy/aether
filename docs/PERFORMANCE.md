# Development measurements

These are revision-specific development measurements, not frozen-candidate or
integrated release benchmarks. Raw samples and limits are retained for each case.
Do not compare unlike payloads, queue depths or measurement boundaries.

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

[Primary evidence](../benchmarks/ipc/evidence/README.md) preserves all raw forward
and reply one-way samples, RTT/completion distributions, throughput, process CPU,
RSS, affinity, call counts, context switches and source-derived copy accounting.
RTT p50 ranges were 8.702–9.905 us (Aether), 8.124–9.411 us (direct slot) and
12.938–13.135 us (SEQPACKET). The separately configured RPC completion p50 range
was 22.528–22.954 us. These are observations on a busy, unpinned host with substantial
tail variation, not a general performance ranking. Connection setup was excluded.

```sh
tools/build.sh benchmark ipc --sdk /path/to/linux-ipc-sdk.tar.gz --out /tmp/ipc-samples
```

## Actual RTOS simulator comparison

The [ThreadX harness](../benchmarks/rtos/README.md) uses the actual pinned Linux
simulator kernel with persistent tasks and matched waits. Native queue versus
Aether channel uses a 32-byte payload; native semaphore versus Aether endpoint is
payload-free. The pinned run verified 500 samples per mode plus 512 clock pairs.
Matched medians were about 132–136 us while maximum delays reached 8.87–13.94 ms.
This does not establish a winner or predict MCU timing. Scoped allocation wrappers
observed no referenced allocator calls during sampling; pthread reserved stack
sizes are not stack high-water measurements.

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
claimed. See [firmware evidence](../tools/ipcgen/test/fixtures/core/baremetal/text-qualification.txt).

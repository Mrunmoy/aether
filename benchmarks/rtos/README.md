# Matched ThreadX simulator measurements

This finite host benchmark compares two pairs under the real pinned ThreadX Linux
GNU simulator, not mocks and not a physical microcontroller:

| Pair | Native baseline | Aether path | Common conditions |
|---|---|---|---|
| Message round trip | ThreadX queue send/receive | Aether channel send/receive | 32 bytes each direction, capacity one, one outstanding exchange |
| Readiness round trip | ThreadX semaphore put | Aether endpoint authorization/notification callback invoking the same semaphore put | Payload-free wake, sequence checked under the same mutex |

Both paths use the same persistent client/server tasks, priorities 4/8,
priority-inheriting context mutex, two native semaphores, wait timeout, task stacks,
clock and payload-integrity checks. Native queue operations use `TX_NO_WAIT`;
queue blocking/direct handoff is deliberately excluded so both paths use identical
semaphore/task synchronization. The native baseline also takes the external mutex,
although native ThreadX queues do not require it: these are integration-cost
comparisons under the same serialization contract, not the fastest possible
native queue configuration. The channel additionally checks generation/contract;
the endpoint additionally checks registration/generation/authorization/readiness.
Those semantic costs belong to the measured Aether paths.

Each sample measures one complete round trip from before client publication to
after response receipt/check, with `CLOCK_MONOTONIC_RAW` nanoseconds. Sampled modes
are deterministically shuffled in every four-mode round. Sixty-four rounds warm
all modes first. Each complete round sleeps one ThreadX tick outside the timed
interval, and the process requests nice +10 (the pinned port also lowers task
priority). The same tasks and objects persist across all samples. There are no
additional Aether receiver tasks or task recreation between paths. The server
must reach `TX_COMPLETED` before terminate/delete; no active pthread is cancelled
through an Aether/C++ noexcept frame.

## Running and evidence

```sh
THREADX_REPO=/path/to/threadx benchmarks/rtos/run.sh --revision COMMIT \
  --samples 500 --seed 20261210 --output /tmp/threadx-benchmark-pinned
```

The runner reads exact ThreadX commit
`4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae` using Git archive. It never modifies or
builds in the dependency repository. Aether inputs also come from the selected
exact Git commit. `--development` explicitly selects an unpinned working snapshot.
The new output directory retains both source archives and hashes, exact kernel
revision, binary hash, executable `size`, configure/build/run logs, raw individual
CSV samples and terminal JSON. The runner defaults to 500 samples per mode;
16–4096 are accepted, with a 120-second external timeout. This is finite
qualification, not an eight-hour endurance run.

`verify.py` independently recomputes all nearest-rank p50/p95/p99/max values from
raw samples and checks count/index consistency. CSV execution sequence reconstructs
actual mode order; the separate clock-pair samples quantify timestamp overhead,
which is not subtracted. The benchmark verifies every payload, sequence, exact
completed count and native callback count before emitting its pass marker. Do not
use an absent/partial report or failed exit as a completed benchmark.

## Footprint, stack and allocations

JSON records the actual `sizeof` values of both queue-plus-storage pairs, the
endpoint registry/entries, common native synchronization objects, task control
blocks, explicitly supplied stack arrays and measurement-only arrays. Executable
`size` contains the whole combined benchmark, ThreadX simulator and all four
paths; it cannot establish a per-path linked-text delta or MCU flash/RAM size.
Process peak RSS includes hosted runtime/thread resources.

The pinned `ports/linux/gnu/src/tx_thread_stack_build.c` calls `pthread_create`
with default attributes and sets a fake ThreadX stack pointer. The benchmark uses
`pthread_getattr_np` to report actual host stack reservation, separately from the
supplied placeholder arrays. It reports `stack_high_water_supported=false`:
scanning ThreadX fill patterns here would not measure real task-stack usage.
Physical ThreadX port stack-high-water qualification remains outstanding.

Link wrappers observe malloc/calloc/realloc/free/aligned_alloc/posix_memalign
references from the benchmark and statically linked libraries. Atomic counters
record per-sample calls/frees/requested bytes across all participating threads,
including any observed platform calls. They do not intercept allocator internals
within dynamically linked libc or prove the entire simulator is allocation-free.
Requested bytes are not live heap occupancy. Startup, warmup, report formatting,
thread creation and teardown fall outside the sampled counter deltas. Both paths
use the same instrumentation; allocation counters are read outside timed regions.

## Interpretation limits

Linux pthread scheduling, ThreadX's Linux scheduling port, signals, host load,
frequency scaling and unpinned CPU placement affect distributions. Actual pthread
policy/priority are recorded; an attempted RT priority in the upstream port does
not imply it was granted. No superiority claim, cross-platform timing claim,
MCU interrupt latency, physical serial timing, Aeolus integration or whole-system
zero-allocation claim follows from these host observations. Repeat on a controlled
host and relevant physical ports before drawing performance conclusions. For small
sample counts p99 may equal the maximum; confidence intervals are not supplied.

## Recorded development sample

`evidence/development-*` retains the 500-per-mode run (plus 512 clock-pair samples)
with seed 20261210 and 64 warmup rounds. Every payload/count check passed, and the
verifier recomputed all 2,512 samples and summary quantiles. Recorded p50 round
trips were approximately 127/124 microseconds for native queue/channel and
123/125 microseconds for native semaphore/endpoint. Tails reached multiple
milliseconds; these noisy host observations do not establish a winner.

Both queue-plus-storage pairs measured 272 bytes in this Linux ABI, while the
endpoint registry and two entries added 88 bytes. Common synchronization and
host resources are reported separately. The wrapped allocator references observed
zero calls during measured intervals; this is limited instrumentation, not proof
of simulator-wide no-allocation behavior. Actual pthread scheduling was SCHED_OTHER
(policy0, priority0), and each task reserved an 8 MiB host stack. Peak process RSS
was 3,584 KiB. Exact values, samples, binary/source hashes and development snapshot
status remain in the evidence files; this is not commit-pinned acceptance evidence.

The subsequent `pinned-cf0306f-*` run uses exact committed Aether source `cf0306f`
and the same pinned kernel, 500 samples/mode, seed 20261210 and matching conditions.
All 2,512 raw samples and distributions verified. Its p50 values were 136,317 ns
(native queue), 132,397 ns (channel), 133,577 ns (native semaphore) and 134,323 ns
(endpoint); maxima ranged from 8.87 to 13.94 ms. The tails again show hosted
scheduler variability, not a portable performance ranking. Measured wrapper
allocation counts were zero within sampled intervals, with the limitations above.
Both queue/storage pairs remained 272 bytes, endpoint state 88 bytes, host pthread
stack reservation 8 MiB each, SCHED_OTHER policy0/priority0, peak RSS 3,328 KiB.
This is commit-pinned **Linux simulator benchmark evidence**, not physical MCU,
stack-high-water, whole-process no-allocation or endurance qualification.

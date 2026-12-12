# H743 reusable mixed workload

This is qualification code using the published production Aether APIs, not a new
runtime implementation. `mixed_workload` retains the same channels, RPC tracker,
registry, publisher, ledger and caller storage throughout a run. `step(client, now)`
and `step(server, now)` each perform bounded work. Every method, snapshot and actual
payload access requires **one external serialization domain**. Concurrent tasks
must use the platform lock; the local channel/ledger are not advertised as
concurrently safe. Bare metal alternates the identical two roles directly.

Each completed round submits four typed requests, with two successful responses,
one local cancellation and one deadline expiry. The server executes each C99
request decode/response encode once, retains four prepared outputs, and publishes
responses in reverse order. The capacity-one production response channel rejects
one deliberately attempted second publication. The response is retried from retained
storage after the client frees capacity; no handler reruns. Both successful
completions reject a zero-length collection buffer, remain retained by the actual
tracker, then decode through the generated C++20 response codec. Cancellation does
not cancel remote execution; both late responses are checked.

Two separately registered endpoint handles are removed and proven stale each
round. A pair of notifications sent before the server can acknowledge coalesces
into one native callback. Callback counts depend on task interleaving; they are
recorded, not given a false fixed per-round formula. Each accepted request owns
pending storage until terminal collection. Request IDs and table generations are
not reset between rounds.

The ownership sub-scenario runs under the client role's serialization boundary.
It is a controlled two-subscriber model, not a claim of two independently running
subscriber tasks. Fast and slow subscribers have separate capacity-one queues.
Two publications deliver three descriptors and reject one slow delivery. Actual
shared payload bytes are verified through three borrowed views. Full-queue rejection
occurs before borrowing, as implemented by production `publisher`; this does not
exercise a failed-publication lease rollback. A held slow lease is retired only
after the fixture stops all represented borrower access, first exercising denied
retirement. A live fast lease prevents premature reclaim. Its release experiences
an injected reclaim failure and explicit retry. A second resource exclusively
transfers from owner 1 to owner 2 with a fresh generation; the old descriptor
rejects before a new borrow/release completes. This models platform-confirmed
quiescence and authorization; it does not revoke another task, DMA or MPU mapping.

For N complete rounds terminal checks require:

| Count | Expected |
|---|---:|
| submissions / handler executions | 4N each |
| responded / cancelled / expired / late | 2N / N / N / 2N |
| pending full / response full / response retry / short output | N / N / N / 2N |
| endpoint registrations / removals / stale rejections | 2N each |
| coalescing probes | N |
| publications / deliveries / subscriber rejections / payload checks | 2N / 3N / N / 3N |
| resource registrations / borrows / lease releases / retirements | 2N / 4N / 3N / N |
| exclusive transfers / denied retirements / reclaim retries | N each |
| successful reclaims | 2N |

All resource, producer, lease and pending-reclaim counts reach zero before each
round completes. Finish is permitted only at a round boundary; it shuts down RPC,
publisher and channels after draining. `verify.py` checks terminal arithmetic and
actual elapsed ticks against the requested seconds; it does not establish flash,
probe, compiler, binary or clock provenance. The root runner must retain those
separately with platform PASS/exit status. A missing terminal record is failure,
not permission to sum shorter runs.

## Platform integration and interrupt legality

`platform.h` defines the narrow hooks. `aether_h743_baremetal`,
`aether_h743_producer` and `aether_h743_consumer` are entry points in `runner.cpp`.
The producer placement-constructs caller-owned static workload storage explicitly;
no global C++ initialization or heap is needed. The platform must provide a real
monotonic 64-bit tick snapshot, its frequency, core clock and an enabled cycle
counter. A 32-bit hardware tick must be extended without wrap or torn reads.

Core calls are **task/main context only**. A SysTick/timer IRQ may update the
platform time and set a native role notification, using that kernel's documented
ISR-safe primitive and required interrupt priority. It must not call Aether's
registry, ledger, channels, tracker, generated handlers, lock or report routine.
No IRQ-to-thread message ring is introduced by this harness. Native notifications
are coalescing readiness tokens; they carry no payload and are not event counts.
The platform owns atomic check/arm/wait behavior and must preserve a token arriving
between unlock and wait. `h743_wait` must return within its supplied tick bound.
Notification failure must produce a platform failure, not silently disappear.

The workload contains no DMA or cross-core shared regions. Cache enable/disable,
MPU attributes and any UART/DMA ownership are platform evidence, not properties
inferred from these tests. A cache-disabled run cannot qualify D-cache maintenance
or DMA coherency. Platform reports must state the actual configuration. Cortex-M7
cycle counts measure the configured clock/cache state only.

## Reporting and measurement scope

The runner snapshots state under the common lock and formats fixed-size lines
without allocation. UART transmission occurs outside measured step intervals and
outside the workload lock. DWT deltas aggregate bounded step CPU cycles; lock-wait
cycles are recorded separately, and each individual interval must be shorter than
one hardware-counter wrap. Aggregate counters are 64-bit. These values are not
cross-task message latency distributions or an overhead-free baseline. The separate matched primitive phase described below provides native-operation
comparisons without changing those aggregate metric meanings.
Stack capacity/unused bytes and timer IRQ counts are platform hooks; capacity zero
means unsupported, not zero stack use. Native stack observations are not worst-case
bounds. Provenance strings are supplied by compile definitions
`AETHER_H743_PLATFORM_NAME` and `AETHER_H743_REVISION`; duration defaults to 10 s
and is configured by `AETHER_H743_DURATION_SECONDS` on `aether_h743_runner`.

## Build and allocation auditing

Add this directory and link `aether_h743_runner`; set
`AETHER_H743_WORKLOAD_HOST_TEST=OFF` for firmware. CMake generates both C99 and C++20
bindings from `measurement.idl` using the existing ipcgen. C99 code compiles as C99;
it calls the production generated codecs, while C++ uses the generated codecs and
production core tracker. The linked lite target satisfies generated service helper
references; this particular state machine does not claim a C99 byte-stream service
or physical USB exchange.

`allocation_guard.c` can be linked with `--wrap=malloc`, `--wrap=calloc`,
`--wrap=realloc`, `--wrap=free`, `--wrap=aligned_alloc`, and
`--wrap=posix_memalign`. It fails on intercepted calls, including outside the hot
path. Use static kernel objects and record coverage/exclusions: link wrapping does
not intercept arbitrary inlined/custom allocators. Independently audit the final
ELF/map for allocation, exceptions, RTTI and atomic runtime helpers. Placement new
is not heap allocation. The platform owns its startup/printf/libc footprint.

Host functional tests exercise 1,000 rounds with deliberately uneven role progress
and reject regressing caller time. Host results establish state-machine accounting,
not board, ISR, cache, UART or actual RTOS execution. Physical evidence is recorded
only by the designated hardware owner.

Matched primitive phase: before workload initialization, 128 raw samples per
operation alternate forward/reverse ordering. Channel send+receive uses 32 bytes,
capacity one, as does the dedicated native queue. Endpoint notify+ack invokes a
dedicated native semaphore signal+nonblocking consume callback; its baseline is
that identical native semaphore pair directly. Each measurement holds the common
caller lock; lock acquisition/release and UART are outside the cycle interval.
Status branching is included; byte comparison occurs afterwards. These are
same-task primitive costs, not cross-task wakeup or one-way latency. Native
measurement objects add their own static storage and do not service workload
wakeups. Baremetal direct-copy/volatile-flag baselines are not RTOS queues. Raw
samples include interrupt/preemption effects and no minimum-overhead subtraction.
The verifier reports nearest-rank p50/p95/p99/max and checks the complete inventory.

Terminal `cache_state` exposes actual CCR I/D-cache enable bits as bit1/bit0.
`irq_events` is actual SysTick-hook entries for baremetal/FreeRTOS/ThreadX; the
Zephyr hook counts all ISR entries. Those counters have distinct scopes and must
not be ranked against each other. Native timer events are a separate counter.
Cycle samples require each timed region to finish before one 32-bit DWT wrap.
The deterministic host runner uses synthetic clocks only to test control flow,
formatting, arithmetic and verifier rejection; its cycles are not timing evidence.
Host tests intercept ordinary C++ allocation and wrapped C allocation calls.

## Request and fan-out timing scope

An optional measurement-only cycle callback records actual request submit-to-successful
response-accept intervals. There are two successful RPCs per round; cancelled and
expired requests are excluded from this distribution. The first 128 successful
requests retain request ID, unsigned DWT cycle delta and coarse elapsed tick span.
All successful requests additionally contribute count/sum/max and maximum tick span.
The verifier rejects any maximum span whose quantization bound could reach one full
32-bit DWT revolution. This is particularly important at 64 MHz (about 67 seconds).

The tick spans are actual coarse RTT observations through the task/superloop path,
including intentional response backpressure, scheduling and interrupt delays. DWT
cycles are supplementary cycle observations: a target may gate that counter in
sleep. They must not be converted into precise wall-time RTT without independently
qualifying the target's sleep-clock behavior. The first 128 samples are a bounded
initial window, not random sampling or an endurance-wide percentile distribution.

The first 128 synchronous `publisher.publish` calls also retain cycles and outcomes:
alternating two successful deliveries, then one delivery plus one full subscriber.
These measure local descriptor fan-out/lease operations, **not** asynchronous
subscriber access latency. Publication shares the existing 64-byte payload without
copying it. Each represented payload is checked three times per round. Both arrays
reside in static workload storage; they do not consume RTOS task stacks. Raw samples
are emitted only after workload stop and outside reported elapsed workload time.

`verify.py` computes distinct distributions, exact count checks, successful reply
and represented shared-buffer delivery rates, and source-derived logical byte totals.
Per completed round those selected copies are: 512 channel bytes for request/response
send+receive, 182 local RPC framing/completion/collection bytes including the rejected
response attempt, and 240 publication descriptor send+receive bytes. Request/response
application payloads are 14 encoded bytes, including the generated six-byte schema
prefix; the semantic record is eight bytes. These are not matched to the independent
32-byte native same-task queue primitive. Primitive queue buffers are aligned to four
bytes for ThreadX's ULONG API, and its send+receive represents 64 logical bytes.
Initialization, scalar encoding, metadata, validation and bus/cache effects are
excluded from these copy totals. No hardware bandwidth claim follows from them.

The derived `protected_step_elapsed_cycle_fraction` divides the measured client plus
server protected-step intervals by tick-derived elapsed time and configured CPU
frequency. It includes measurement overhead and interrupt/preemption time within
those intervals. It excludes waits, the primitive benchmark and UART reporting.
**It is not CPU utilization.** Lock-acquisition intervals may overlap another task's
protected step, so they are reported separately and never added to that fraction.
Actual ISR notification counts are distinct from workload-generated native signals.

Physical acceptance must also join ELF/build/profile provenance, expected cache
configuration and the platform's explicit terminal PASS. `verify.py --cache-state N`
can enforce the independently recorded cache mask. The base parser does not infer a
build profile from arithmetic. It rejects an explicit platform terminal FAIL, but
its host-control-flow test deliberately supplies synthetic timing without a hardware
PASS/probe claim. Diagnostic capture capacity must retain all 128 primitive, 128 RTT
and 128 fan-out records plus checkpoints; raw UART streaming or a suitably bounded
larger diagnostic buffer is required before calling a capture complete.

The single reused formatter buffer is 2048 bytes. Build identifier strings are
compile-time bounded to 128 combined bytes. The host verifier expands every
actual terminal numeric field to the maximum 20-digit uint64 width and checks
that this complete field inventory fits, including newline and NUL. Timing
samples are separate bounded lines rather than appended to the terminal record.

A separate physical CPU-duty estimate uses the platform's actual SysTick samples
of the interrupted context. The runner snapshots total/idle sample counters after
the initial primitive benchmark, then reports window deltas and integer
`cpu_nonidle_ppm = (total - idle) * 1000000 / total`. The verifier requires a positive
terminal sample count, idle <= total and exact integer arithmetic. This is a
**tick-sampled non-idle residency estimate**, not exact CPU utilization. It includes
the workload observation window and checkpoint UART reporting; it is distinct
from protected-step cycle fraction. ISR service time, 1 ms granularity and phase
aliasing of periodic work limit inference. Platform-specific idle identification
and coherent counter capture must be recorded in the build/profile evidence.

`H743_START` is emitted after benchmark/initialization/clock baselines and before
any workload step; server entry is gated until this marker has been emitted.
`H743_STOP` is emitted after the finished snapshot and worker stop, before bulk
terminal metrics/raw sample output. Both carry platform, revision, requested
seconds and tick metadata; the verifier requires one ordered matching pair.
Nominal firmware ticks are **not** proof of eight hours of physical elapsed time.
The capture owner must timestamp START and STOP with a host monotonic clock, apply
a conservative reception margin (for example two seconds), and independently
require at least 28,800 seconds. A 29,700-second nominal firmware target provides
clock-error margin; acceptance still depends on observed host time. Final UART
sample printing is outside this start/stop interval. CPU sample snapshots include
the small start/stop marker overhead, distinct from the protected-step intervals.

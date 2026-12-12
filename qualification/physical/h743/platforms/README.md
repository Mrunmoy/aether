# H743 physical qualification build adapters

These fixtures link unchanged production Aether core, wire and C99 lite code. The
build driver never opens a probe, UART or network connection and never changes a
dependency checkout. Compilation is not physical execution evidence. Root-owned
flash/capture tooling exclusively controls the allocated hardware.

## Hardware and native contracts

The board is STM32H743IIT6: flash at `0x08000000` (2 MiB), AXI SRAM at
`0x24000000` (512 KiB), DTCM at `0x20000000` (128 KiB). Common startup/board mapping
is based on the MIT-licensed Hephaestus committed precedent
`eb587d365a2453753587c3d1432fad3e67f87cab`, retaining attribution in source.
The previous suggested `hephaestus-m12` directory did not exist; the committed
precedent was read from `/home/mrumoy/sandbox/cpp/hephaestus` without modifications.

All profiles request HSI 64 MHz, 1 kHz native ticks, USART1 PA9 TX/PA10 RX,
115200 baud (common BRR556). No alternate pins are probed or configured. Root
must record actual board identity and clock/cache observations during execution.
The cache-off profile leaves instruction/data caches disabled. `--cache` enables
both caches through pinned CMSIS support (common startup) or Zephyr's CMSIS-backed
cache configuration. Payloads reside in ordinary CPU-accessible SRAM and consumers
are on the same core; this does not qualify DMA or cross-core cache coherence.

The workload platform interface is declared by `../workload/platform.h`. All
Aether operations and payload reads are task/caller context, externally serialized
with a native mutex (baremetal executes the roles sequentially). ISR code only
updates native readiness/counters:

| Profile | Native readiness and timer | ISR-to-task path | Completion |
|---|---|---|---|
| Baremetal | volatile readiness flags and SysTick | SysTick records producer readiness | Sequential roles; producer terminal |
| FreeRTOS | static task notification bits, static mutex, software timer | Every tenth tick uses `xTaskNotifyFromISR` and conditional yield | Consumer self-suspends; producer terminal |
| ThreadX | ceiling-one semaphores, mutex, periodic native timer | Every tenth SysTick uses ISR-legal ceiling semaphore put | Consumer returns normally; producer terminal |
| Zephyr | ceiling-one semaphores, mutex, `k_timer` | Timer expiry runs in ISR and gives producer semaphore | Consumer returns normally; producer terminal |

These native kernels have their own scheduler/timer/idle machinery; Aether creates
no receiver or scheduler thread. The FreeRTOS software-timer command queue is a
kernel facility, not an Aether staging-message queue. Dedicated capacity-one
32-byte queues and native binary semaphores used for baseline measurements are
fixture storage separate from workload transports. Baremetal uses an explicit
volatile 32-byte slot with copy-in/copy-out and a readiness flag. Those baselines
have narrower semantics than the Aether APIs. Native ThreadX queue buffers require
four-byte alignment, supplied by the workload benchmark.

`h743_ticks()` is real native time. FreeRTOS/ThreadX/baremetal promote their 32-bit
tick count; runs are restricted to 86400 seconds or less, below the 49.7-day wrap
at 1 kHz. DWT cycle samples use unsigned modulo subtraction and only span bounded
short operations. Protected-step cycle fractions exclude kernel, logging, idle
and other execution; they are not total CPU utilization.

## Diagnostic storage and stack observations

`h743_log_buffer[65536]`, `h743_log_total` and `h743_terminal_status` have stable C
symbols in non-cacheable DTCM. The log is a circular mirror of text output, not a
substitute for actual UART qualification. Chronological byte `i` is at `i % 65536`;
only the last 65536 bytes are retained. Root should reject a finite mirrored log
as complete if total exceeds capacity. Read after terminal; do not halt a timed
run to inspect it. Normal status is `0x600d`; bounded UART TX-ready/drain failures
are `0xee`/`0xed`. Actual terminal status commits after the final UART drain.

Common startup reserves 16 KiB of main/exception stack and fills it before any C
frames. Baremetal scans this sentinel without rewriting an active stack. FreeRTOS
reports its native task high-water scan on two static 8192-byte stacks; ThreadX
scans its native `0xef` fill on two static 8192-byte stacks. Zephyr uses
`k_thread_stack_space_get` with initialized stack storage. These are sentinel
observations, not hardware traces: writes equal to the sentinel are indistinguishable
from untouched bytes. Native stack alignment/guard bookkeeping and startup/ISR
stack use must not be confused with task capacity or total memory.

Common fault vectors capture `h743_fault_snapshot[16]` in DTCM: magic, IPSR,
CFSR, HFSR, MMFAR, BFAR, EXC_RETURN, frame address, then R0/R1/R2/R3/R12/LR/PC/xPSR.
The finite build driver audits final Reset/Fault/SysTick/PendSV/SVC vectors as
applicable, ensuring strong handlers survived linking. Zephyr owns its native
exception/vector implementation and uses its separate final linker map.

Allocation wrappers fail the firmware if linked `malloc`, `calloc`, `realloc`,
`free`, `aligned_alloc` or `posix_memalign` are reached. This is not a claim that
all process memory or native OS storage is zero. In particular Zephyr's kernel
heap pool is configured zero, but Newlib requires a minimum **8192-byte available
heap arena** and may make the unused SRAM tail available as its arena. That
reservation/availability is separate from measured allocation calls, kernel
static objects, stacks and the 64 KiB diagnostic ring. Inspect the exact linker
map and configuration; do not report heap RAM as zero.

## Exact committed inputs and tools

| Input | Commit |
|---|---|
| FreeRTOS **kernel**, not umbrella repository | `6cd736cfeb90ad31223c3c74eb17be6c454863f8` |
| ThreadX | `4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae` |
| Zephyr | `4c6971ba90a3231092758d876d03f8d73b41554e` |
| CMSIS | `512cc7e895e8491696b61f7ba8066b4a182569b8` |
| CMSIS 6 | `b2dfbe1a20bbd49c2d2c605073799671074bbb30` |
| Zephyr STM32 HAL/pin definitions | `02baa06ccea3304d1f65ec6550c68e5e300fcc58` |

The initially inventoried FreeRTOS umbrella revision `ff5a96c...` is not the
compiled kernel revision. The driver archives the separate kernel Git repository.
ThreadX uses its actual Cortex-M7 GNU port; FreeRTOS uses its CM7 r0p1 port. No
mock kernel, simulator or patched dependency source supplies physical evidence.

Defaults are installed ARM GNU 12.3.Rel1 for common profiles, ARM GNU 15.3.Rel1
for this Zephyr 4.4.99 snapshot, CMake3.31.6, dtc1.7.2 and the existing Zephyr
Python3.12 environment. The pinned Zephyr snapshot uses the newer ACLE `__rbit`
intrinsic missing from GCC12.3; selecting an installed supported compiler avoids
changing dependency source. Exact store paths, versions and full commands are
retained in each build manifest/log. Compiler/configuration differences prohibit
cross-kernel performance ranking from these fixtures alone.

## Reproducible build-only commands

After root commits the complete fixture, select that full commit (not an
uncommitted worktree). Each output directory must be new:

```sh
python3 qualification/physical/h743/platforms/build.py \
  --revision "$H743_FIXTURE_COMMIT" --platform baremetal --seconds 10 \
  --out /tmp/aether-h743-baremetal-committed
python3 qualification/physical/h743/platforms/build.py \
  --revision "$H743_FIXTURE_COMMIT" --platform freertos --seconds 10 --cache \
  --out /tmp/aether-h743-freertos-cache-committed
python3 qualification/physical/h743/platforms/build.py \
  --revision "$H743_FIXTURE_COMMIT" --platform threadx --seconds 10 \
  --out /tmp/aether-h743-threadx-committed
python3 qualification/physical/h743/platforms/build.py \
  --revision "$H743_FIXTURE_COMMIT" --platform zephyr --seconds 10 --cache \
  --out /tmp/aether-h743-zephyr-cache-committed
```

Use the same `--cache` on/off matrix for all four platforms. `--seconds 28800`
builds an eight-hour workload but does not run or qualify it. `--platform smoke`
is board bring-up only; `--platform uart` links the separately generated C99
physical-wire service, whose protocol/host acceptance is separate from mixed
workload acceptance. `--development` explicitly labels a copied worktree snapshot
and is unsuitable for final committed-source qualification.

Every run preserves source/kernel/module archives and hashes, full configure/build
logs, native configuration/maps, symbols, size output, compiler/CMake identities,
ELF/HEX hashes and commands. Safe tar extraction stays enabled. No independently
running dependency tests are inspected or interrupted, no dependency Git tree is
modified, and no toolchain bundle or publishing action is created.

## Development failures retained by the owner

The first common-vector attempt used assembler weak aliases to an external
fallback symbol; they collapsed vector relocations and sent SysTick to the default
handler. The fix uses explicit relocations and linker `PROVIDE` fallbacks, followed
by binary vector auditing. A later FreeRTOS consumer adapter treated normal
workload completion as error211; it now parks that task so the producer alone
reports terminal results. Neither correction modifies Aether production APIs or
kernels. Root-owned physical evidence retains failed images and observations;
compilation logs retain early Zephyr configuration/toolchain failures.

## CPU residency estimate

`h743_cpu_sample_counts` snapshots two hardware-tick-driven counters with a short
PRIMASK critical section outside measured primitives. Baremetal samples its native
wait flag; FreeRTOS samples the current task against its native idle-task handle;
ThreadX samples whether there is a current task before tick processing; Zephyr
samples the preempted current task's fixed native `idle` name at SysTick entry.
No worker or monitoring thread is added. The workload subtracts samples captured
after primitive benchmarks, reports idle/total ticks and computes non-idle parts
per million over the real workload interval.

This is sampled preempted-context residency, an **estimate**, not precise CPU
utilization. ISR processing is not separately timed, short bursts can be missed,
and periodic work can alias with the 1 ms sampling phase (including a reported
zero non-idle sample fraction while measurable work executes between ticks).
A confidence interval or exact bound on unsampled busy time is not inferred.
Protected-step DWT fractions remain a separate partial-work measurement. Precise
whole-board active/idle/ISR cycle accounting remains outside this fixture.

# Separate finite CPU residency profile

This optional fixture is isolated from frozen candidate
`b8943fcf468fdfd87846f17a6a56eb38467eb73e` and its eight-hour execution.
It changes instrumentation and kernel configuration, not production Aether.
Cross-build success is not physical qualification. Do not replace or interrupt
an endurance image to run it.

TIM2 runs at 1 MHz from the existing HSI64/APB1 clock, without timer interrupts
or DMA. Its sleep clock is enabled; deep sleep is rejected. It is independent
of DWT and SysTick counting, but shares their oscillator. Agreement checks
relative continuity/configuration, not absolute oscillator calibration. The fixture checks
prescaler 63, DIER 0, CEN 1 and sleep-clock enable. It validates and reports
HSI enabled/ready, HSI divider, requested/active system clock, D1/AHB/APB1
dividers, TIMPRE, TIM2 count-up/internal-clock mode and full 32-bit ARR
at the measurement boundaries. A profiling interval must be
positive, at most 60 seconds, and agree with SysTick to 3 ms. Use 10-second mixed
runs, leaving margin for clean shutdown; requesting 60 seconds may fail the
strict bound when draining extends the run. No timer wrap occurs within this
limit. On the board, validate timer continuity through sleep and compare the
START/STOP host wall interval; configuration and cross-builds cannot prove it.

| Platform | Measurement | ISR scope |
| --- | --- | --- |
| Bare metal | TIM2 brackets each explicit WFI instruction | Wake ISR and bracket overhead are included in wait; nonidle is a lower estimate of active execution |
| FreeRTOS | Public `ulTaskGetIdleRunTimeCounter`, native context-switch runtime accounting using TIM2 | Interrupt time is charged to the interrupted task, including idle; scheduler residency, not exact hardware busy time |
| ThreadX | Committed execution-profile kit native idle and ISR totals, TIM2 source | Custom SysTick explicitly enters/exits native ISR hooks; CM7 context switch hooks remain native. Exception prologue/epilogue and context-switch boundary overhead follow native attribution |
| Zephyr | Public `cpu_load_get`, native idle-hook backend using TIM2 counter | Native trace ISR-entry closes idle before the user hook; exception boundary overhead remains. Native result resolution is 1 per-mille |

FreeRTOS has no other priority 0 tasks, no tickless idle, and profiling sets
`configIDLE_SHOULD_YIELD=0` as the native idle-counter API requires. An idle task
may spin; residency measures available scheduler time, not electrical sleep.
ThreadX additionally defines `TX_CORTEX_M_EPK` for the Cortex-M IPSR/nesting
contract. Idle and ISR totals are read coherently from a running task after
those intervals close; the still-open producer thread total is not presented
as a complete partition. Zephyr's native total denominator uses its configured
SysTick cycle source, while idle duration uses TIM2; the explicit elapsed
comparison checks the sources. It has periodic CPU-load logging disabled,
manual snapshots only, and no added active worker or receiver thread. Its
native library contains a static periodic-report timer object which is never
started with period 0. Existing kernel threads remain unchanged in number.

Output uses bounded fixed integer formatting with no libc printf path; overflow
is terminal failure. ELF symbol audits cover public and reentrant allocation,
C++ allocation, exception/unwind, and out-of-line atomic helpers. These are
selected entry-point audits, not claims that every kernel bootstrap or formatting
helper is absent: Zephyr retains `malloc_prepare`, `free_list_add`, and
`z_cbvprintf_impl` in both the base and profiling images.

Counters start after the START line is transmitted and stop before STOP output.
The workload's normal deadline starts slightly earlier; use the recorded
profile interval, not configured duration, as denominator. CPU_PROFILE prints
after STOP; UART formatting is outside the measured interval. Scheduler/IRQ
instrumentation overhead is inside it.32 back-to-back TIM2 read pairs before
the window report min/max whole-microsecond deltas, not a claim that all native
hook costs are removed. Existing tick samples and protected-step cycle fraction
remain separate observations, including their original limitations.

`idle_us_available`/`isr_us_available` distinguish unavailable fields (printed 0)
from measured zero. `nonidle_ppm` derives from elapsed minus native idle for the
first three platforms, and equals native per-mille times 1000 for Zephyr. Integer ppm expresses arithmetic resolution, not measurement accuracy. This
is not a cross-kernel performance ranking. Physical validation should include
idle-dominant and busy-dominant sanity runs if the mixed result contradicts
protected-step observations; such experiments need separate recorded inputs.

## Reproducible build and review

After reviewing and committing this isolated fixture, use its exact revision:

```sh
nice -n 19 python3 qualification/physical/h743/platforms/build.py \
  --revision PROFILE_COMMIT --platform freertos --cpu-profile --seconds 10 \
  --cache --jobs 1 --out /tmp/aether-cpu-qualified-freertos
```

Repeat with `baremetal`, `threadx`, or `zephyr`, and omit `--cache` for off.
The driver preserves exact source/kernel archive hashes and compiler identity.
ThreadX's committed archive closure additionally includes
`utility/execution_profile_kit`; dependency repositories remain read-only.
Zephyr enables `profile.conf` and `profile.overlay`, including its native TIM2
counter child with prescaler 63. Kernel/module revisions and toolchains remain
those pinned by the base fixture's build.py. Nothing automatically flashes.

Initial development cross-builds reuse committed extracted kernel inputs in
`/tmp/aether-h743-kernels`, plus a separate ThreadX archive closure in
`/tmp/aether-h743-cpu-kernels/threadx`; outputs/logs are in
`/tmp/aether-h743-cpu-builds`. They are development checks, not commit-pinned
release evidence. Strict host workload tests and profile verifier tests are
separate from Cortex-M execution.

```sh
python3 -m unittest discover -s qualification/physical/h743/platforms/profiling -v
python3 qualification/physical/h743/platforms/profiling/verify.py UART_LOG \
  --host-seconds OBSERVED_START_STOP_SECONDS
```

Run the existing workload verifier as well. The supplemental verifier rejects
invalid counts, unavailable-field mistakes, timer interrupts, arithmetic
inconsistency, and host discrepancy above 250 ms. That host tolerance includes
UART serialization/host scheduling; it is not timing accuracy. Retain raw UART,
host timestamp records, exact ELF/source hashes, build provenance and all
failed attempts. No physical result is claimed by these development files.

The formatter boundary/overflow test can run with a host C++20 compiler:

```sh
c++ -std=c++20 -Wall -Wextra -Wpedantic -Werror \
  qualification/physical/h743/platforms/profiling/format_test.cpp -o /tmp/profile-format-test
/tmp/profile-format-test
python3 qualification/physical/h743/platforms/profiling/audit_symbols.py \
  --nm ARM_TOOLCHAIN/bin/arm-none-eabi-nm FIRMWARE_ELF
```

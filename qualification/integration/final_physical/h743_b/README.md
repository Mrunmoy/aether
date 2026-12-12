# Published combined H743-B fixture

This optional qualification overlay uses physical adapters preserved at `5d088f0`
and leaves the completed standalone qualification untouched. It builds unchanged
Aether v0.1.0 source, Aeolus v0.1.1 source and Ouroboros v2.0.0 published headers.
The builder requires exact downloaded archive digests and records published
revisions. These are target-ABI source builds, not published x86-64 or Cortex-M4
precompiled archives. No dependency repository is edited or becomes mandatory.

One actual Aeolus executor dispatches both Aether roles on the producer context;
the other native RTOS task parks. Aether readiness notifies Aeolus sources. A
bounded server callback schedules continuation when requests remain. SysTick
notifies a separate source from ISR using PRIMASK synchronization. Absolute
Aeolus timers drive expiry readiness. The scheduler waits at most one native tick
between bounded executor batches; this does not claim a tickless application.
One deferred work slot is filled, a second post is rejected, and the accepted
item is cancelled with one owner-context terminal callback.

Each round submits four generated typed RPCs: two replies, one cancellation,
one expiry and two classified late responses. Independent subscriptions share
one payload; the slow subscription rejects a delivery while the fast one proceeds.
An actual Ouroboros capacity-64 byte ring backs the payload. It exercises write
reservation cancellation, publication, full rejection and a read reservation held
through Aether lease retirement, producer transfer, injected reclaim failure/retry
and ledger quiescence. Only then is the ring read reservation released. Subscribers
read the same address with no payload staging queue or copy.

All four profiles support cache-on/off. This B fixture covers ordinary single-core
memory, not DMA or physical transport recovery. USB/DMA belong to H743-A.
No MCU-to-MCU connection is claimed.

## Reproduction

```sh
python3 build.py --aether /path/aether-source-v0.1.0-9f37b5f2a7fd.tar.gz \
  --aeolus /path/aeolus-0.1.1-src.tar.gz \
  --ouroboros /path/ouroboros-v2.0.0.tar.gz \
  --repository /path/aether --platform baremetal --seconds 10 --cache \
  --out /tmp/new-combined-build
```

Other platforms are `freertos`, `threadx`, `zephyr`. Kernel/toolchain defaults
follow the preserved baseline build driver. Output retains input archives,
fixture content identity, source/kernel archives, commands, firmware hashes,
symbols, maps and manifest. `--cpu-profile` enables separate finite native
residency instrumentation (at most 60 seconds, different measurement overhead).

Capture with preserved `qualification/physical/h743/host/run_board.py`, passing
`--firmware` and `--build-manifest` from the build, `--seconds 10`, `--cache-state 3`
and a new output directory. It selects only probe `E660C0D1C78B2E32`, checks UID
`00340017-3033510A-31373838` before programming, and saves durable timestamped UART.
Run `python3 verify_combined.py /path/capture` in addition to the Aether verifier.
`python3 verify_combined_test.py` tests rejection of missing, duplicated and
inconsistent terminal accounting.

For endurance build `--seconds 29700` for HSI clock margin and capture with
`--minimum-wall-seconds 28800 --timeout 29820`. Require 28,802 host-monotonic
START-to-STOP seconds including receive margin. Do not reset/reflash during a
campaign. Ten-second firmware and one-minute host checkpoints are retained;
an incomplete campaign never counts as eight hours. Start after frozen finite tests.

## Measurement boundaries

Reports retain first-128 RPC RTT/fanout-call distributions, aggregate counts,
fixed storage, stack sentinels, sampled CPU residency and protected-step cycles.
All executor work appears in producer cycles; zero server cycles does not mean
no server work. SysTick sampling aliases with periodic activity; DWT may stop
in sleep and cannot establish wall duration. Allocation wrappers reject guarded
C allocation calls; symbol inventories alone cannot exclude custom allocation.
Zephyr Newlib heap reservation is distinct from allocation calls. Full original
platform and workload contracts remain in the preserved standalone fixture.

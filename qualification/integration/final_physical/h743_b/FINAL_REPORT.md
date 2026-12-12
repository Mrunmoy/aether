# H743-B combined published-library qualification — final report

Status: B eight-hour continuous qualification accepted by independent offline verification. The frozen Aether verifier and combined verifier both returned zero. No hardware or frozen source was accessed for modification. Cross-lane conservative overlap of 29,671.121893 seconds is reported by the campaign supervisor audit; this B report independently verifies its own lane. Archive consolidation and formal hardware relinquishment are recorded in the consolidated report.

## Identity and provenance

Target: STM32H743-B, probe `E660C0D1C78B2E32`, UID `00340017-3033510A-31373838`. The optional overlay preserves standalone qualification at `5d088f0`; it does not change dependency repositories or make Aeolus/Ouroboros mandatory Aether dependencies. The prior standalone eight-hour result of 23,511,804 requests remains separate evidence.

All three packages were downloaded and checksum verified. The embedded application builds exact published source/headers for the target ABI, rather than consuming incompatible x86-64/Cortex-M4 binary archives.

| Package | Published revision | Archive SHA-256 |
|---|---|---|
| aether 0.1.0 | `9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16` | `b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2` |
| aeolus 0.1.1 | `4c814b9c87195cea27483d6d28d1f1d6dbcb6892` | `e83444cc87466b129838ffc3f8e72433de365602393ef7a977754118e254f77c` |
| ouroboros 2.0.0 | `a5898f9649e13f479b29794aad7531c5f0e270c9` | `df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073` |

Frozen fixture content identity: `a6b4c02cfb78eacc4a204980de9539433feb95b9f9806dae385298f7335f95b5`.
Campaign source commit: `078e6f48ec587978a531dc8eee4069dfe1d06cf2`.
Endurance ELF: `/tmp/aether-final-b/accepted-endurance/build/firmware/aether_h743`, SHA-256 `2b94921d9557532438a20e5c9f1b9cc671622b676c8d329f3b732e472ca10d4c`.
Build source archive SHA-256: `a9683ea6a93abbfaab744de6ce652a7cbacce2725948be9c982c7f4f863e9fc5`.
The campaign specification pins manifest, firmware, archive and verifier hashes. Published-content comparison confirms 134 Aether runtime/generator files, 13 Aeolus files and 11 Ouroboros headers match package bytes. Fixture overlays and generated application code are separately attributed.

## Finite physical results

All four profiles ran with cache enabled and passed the preserved Aether verifier plus independent combined verifier. Durations below are observed finite host durations, not eight-hour evidence. Every row additionally passed the separately accounted startup recovery check.

| Profile | Host seconds | Mixed rounds | Requests | Replies | Cancellations | Expiries | Typed deliveries | Unused producer/main stack bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| baremetal | 9.938229 | 3329 | 13316 | 6658 | 3329 | 3329 | 9987 | 11408 |
| freertos | 10.122155 | 3329 | 13316 | 6658 | 3329 | 3329 | 9987 | 3212 |
| threadx | 10.126042 | 3330 | 13320 | 6660 | 3330 | 3330 | 9990 | 3188 |
| zephyr | 10.123675 | 1665 | 6660 | 3330 | 1665 | 1665 | 4995 | 3376 |
| cpu-baremetal | 10.122276 | 3330 | 13320 | 6660 | 3330 | 3330 | 9990 | 11408 |

The CPU row is a separate instrumented finite image, not the endurance binary. Stack sentinel values are observed remaining headroom, not a proof of worst-case demand. All work roles execute on the producer context; the other RTOS task parks.

| Profile | ELF SHA-256 | text / data / bss bytes | Startup logical recovery cycles |
|---|---|---:|---:|
| baremetal | `240c8d216158056c74ccb5d64a48736d9641fbd1347dff610925f3eb8c47bd12` | 31808 / 0 / 77280 | 10271 |
| freertos | `863f5ddb687a942694666b03e0e81ceccf81497a121d0704d9d4190272346cbe` | 39837 / 8 / 97768 | 10376 |
| threadx | `c6afcccf8286e23ecdf020ff3ef8df228aa6ddefcc3cf27a68a718b7201d1292` | 39644 / 8 / 95880 | 10266 |
| zephyr | `a8974e80aedae08b25a269c617d6c4bdadd19578f845e7bb4101e364a6e5ceff` | 50668 / 304 / 105669 | 9386 |
| cpu-baremetal | `c650dc8636ad8f6857354c57bcd3d87090b85b01b03727a050a007595eb34e37` | 34736 / 8 / 77424 | 10342 |

ELF section sizes include statically reserved platform memory; they are not peak live allocation. The final host fixture passed 1,000 mixed rounds and the independent verifier passed 22 tests, including histogram/accounting rejection cases.

## Workload, ownership and exact accounting

One actual Aeolus executor dispatches bounded Aether client/server callbacks. Native readiness signals coalesced sources; remaining server work schedules explicit continuation. SysTick invokes ISR notification with PRIMASK synchronization. Absolute-start periodic-skip one-millisecond timers drive deadline readiness. The application waits at most one native tick between bounded batches; it is not tickless or a nearest-deadline-only scheduler. The one-slot deferred-work path rejects a second item and executes one cancellation terminal callback.

For N fully completed mixed rounds, exact acceptance requires:

| Observable | Expected |
|---|---:|
| Accepted requests / handlers | 4N each |
| Replies / cancellations / expiries | 2N / N / N |
| Classified late responses | 2N |
| Publications / successful deliveries / slow-subscriber rejection | 2N / 3N / N |
| Typed decodes / validated payload deliveries | 3N each |
| Logical typed encoding / materialization bytes | 64N / 58×3N |
| Registered resources / completed reclaims | 2N each |
| Reservation cancellation / ring-full / zero-copy reclaim | N each |
| Ledger-full / typed-length rejection | N each |
| Producer transfers / reclaim retries | N each |
| Request-full / response-full / response retry | N each |

The generated typed topic shares one 64-byte encoded Ouroboros reservation between subscribers. The generated codec writes 64 encoded bytes per round and materializes 58 semantic value bytes per decode. These sizes are logical copy inventory, not hardware memory traffic. The descriptor/lease transport adds no payload staging queue; zero-copy describes encoded-buffer ownership, not a copy-free codec or copy-free RPC path.

The read reservation remains live through leases, producer ownership transfer, retirement, an injected reclaim failure/retry and complete ledger quiescence. Assertions require zero outstanding resources, producers, leases and pending reclaims before releasing the read reservation. Full-ring, write-reservation cancellation, capacity-one ledger exhaustion and a short typed descriptor rejection are explicit. Slow-subscriber backpressure does not prevent the independent fast delivery.

Startup recovery is accounted separately: five accepted requests yield two replies, one cancellation, one expiry and one transport failure. All five results are collected once; five duplicate takes and one stale-generation response are rejected. Five old requests drain; the channel closes/reopens into generation two and a fresh response succeeds. One real Aeolus work callback executes this check. Its DWT cycle cost is a local injected core-recovery measurement, not physical reconnect latency.

## Metrics and interpretation

Bounded all-sample histograms cover every successful mixed RPC response (65 tick bins) and each publication outcome (33 cycle bins each), using 1,048 fixed bytes. Bin zero represents zero; bin i>0 represents [2^(i−1), 2^i−1]. The verifier checks exact bin inventories, nonnegative/in-range metrics, category totals and aggregate maxima. First-128 exact samples remain available; campaign percentiles must be reported as bin intervals, not precise estimates from those first samples.

Finite RPC p50/p95/p99 histogram bounds are 2–3 native ticks for baremetal, FreeRTOS and ThreadX, and 4–7 ticks for Zephyr. These are measured interval bounds, not latency guarantees. RPC RTT includes scheduling and intentional backpressure; fanout timing measures the local synchronous publish call, not subscriber completion latency. DWT can stop in sleep, and neither DWT nor firmware ticks independently proves wall duration. Throughput should use accepted terminal totals divided by verified host-monotonic duration, with logical represented payload bytes distinguished from unique payload generation.

The separate final native CPU profile reports 10,086,060 microseconds elapsed, 5,918,639 microseconds in the WFI bracket and 413,186 ppm (41.3186%) non-idle. Wake ISR time is inside that WFI bracket; this is not an exact active/idle/ISR decomposition. One-millisecond SysTick sampling aliases strongly with periodic work. RTOS sampled residency and protected-step cycles remain estimates/elapsed intervals, not exact CPU utilization. Zero server cycles reflect execution on the producer task, not absence of server work.

All six final firmware images (four profiles, separate CPU image, endurance image) have empty guarded allocation/exception/atomic symbol review lists. Guard wrappers fail intercepted C allocation calls. Symbol absence does not exclude arbitrary custom/inlined allocation, and Zephyr Newlib arena reservation is not measured allocation.

## Continuous campaign final acceptance

B completed **39177332 accepted mixed requests** in **29683.955801923 host-monotonic seconds** (8.2455 hours), exceeding the required 28,802 seconds including reception margin. All 2970 firmware checkpoints advance exactly 10,000 ticks; timestamps and progress counters are monotonic. Checkpoint gaps range 9.914493–10.064120 seconds. Every checkpoint and terminal reports cache state 3 and fault line zero. No fault markers were found. Exactly one START and STOP reconcile to the saved runner result.

| Final mixed observable | Count |
|---|---:|
| Completed rounds | 9794333 |
| Accepted / handled requests | 39177332 each |
| Successful replies | 19588666 |
| Cancellations | 9794333 |
| Expiries | 9794333 |
| Classified late responses | 19588666 |
| Publications | 19588666 |
| Typed deliveries / decodes | 29382999 each |
| Slow-subscriber rejections | 9794333 |
| Registered resources / reclaims | 19588666 each |
| Producer transfers / reclaim retries | 9794333 each |
| Typed encoding logical bytes | 626837312 |
| Typed materialization logical bytes | 1704213942 |

The independent combined verifier reconciled all per-round equations, recovery outcomes, terminal uniqueness, all 131 histogram bins and aggregate maxima. Startup recovery remains separate: five accepted/collected requests, two replies, one cancellation, one expiry, one transport failure; five duplicate takes and one stale-generation response rejected, two generations, one executor callback, 10362 local DWT cycles.

All-sample p50/p95/p99 bounds are 2–3 ticks for RPC RTT, 2,048–4,095 cycles for full fanout and 1,024–2,047 cycles for partial fanout. Observed maxima are 110 RPC ticks and 2472 fanout cycles. RPC histogram population is 19588666; full and partial publication populations are 9794333 each. First-128 exact samples are separately retained and are not substituted for campaign distributions.

Using measured host duration, throughput is 1319.815063 accepted requests/s, 659.907532 replies/s and 989.861297 deliveries/s. The older verifier's `observed_rates_per_second` uses firmware elapsed ticks; keep that original evidence but label the host-based rates distinctly.

Campaign fixed workload storage is 8232 bytes. The 16,384-byte main/producer stack retains 11360 bytes of observed sentinel headroom (5,024 bytes touched). Sampled non-idle residency is 10697 ppm, approximately 1.0698%; periodic sampling aliases and is not actual CPU utilization. Protected-step elapsed-cycle fraction is 0.388199, also not CPU utilization. The independent finite native CPU profile above remains the better bracketed observation, with its own limitations. A fresh offline symbol audit of the captured final ELF passes with no forbidden symbols (`symbol-audit.json`). Endurance ELF sections are text 31,816, data 0 and bss 77,280 bytes. No custom allocation absence is inferred from symbols alone.

The captured ELF, frozen source archive, capture verifier and all B-related specification inputs were rehashed successfully. UART SHA-256 is `310b581900661693068d002d329cf0770953c366c5571f04a812779bfcb6bbc4`. `verification.json` records full results, combined counts/histograms, host-derived metrics and artifact hashes. `combined.stdout`, `aether.stdout`, their stderr files and command/return-code JSON retain independently rerun verifier evidence. `verify_final.py` reproduces offline assertions.

All failed development attempts, superseded finite images and exact source/package archives remain retained separately. Do not replace frozen campaign binaries/source with post-format rebuilds. Mid-round checkpoint discrepancies were correctly treated as pending outcomes; final terminal equality now establishes completed accounting.

## Remaining requirement audit

No further missing achievable B workload feature was found against the requested asynchronous RPC/cancel, typed pub/sub, event execution/absolute deadlines, ownership transfer, independent backpressure, bounded exhaustion, ISR notification, logical recovery and terminal accounting list. All four requested runtime profiles have finite physical passes. The uninterrupted duration, independent final acceptance and retained metrics milestones are now complete for B. Exact CPU utilization and arbitrary allocation absence are not established by the available instrumentation; their evidence limits must remain visible.

B does not exercise physical external transport interruption or DMA: those are separately assigned to A. Its recovery claim is the startup logical transport-failure/generation test. Pi-to-B UART communication is separately retained finite evidence using a different Aether-only image; it must not be folded into this combined firmware's totals. No direct MCU-to-MCU link is claimed. No new firmware changes or repeat standalone endurance are indicated by this audit.

## Post-campaign cleanup and validation

A read-only canonical formatting audit at frozen commit 078e6f4 found eight failing files among 171 tracked C/C++ files: five baseline-identical inherited qualification files and three new Pi fixture/generated files. All A/B new C/C++ files pass. The unapplied minimal patch and raw checks are under `/tmp/aether-final-b/observations/format-audit/`; formatting only copies of those eight made the complete canonical check pass.

After retaining frozen campaign evidence, format only the audited files with recorded clang-format 23.1.0: `qualification/physical/h743/platforms/baremetal/smoke.cpp`, `freertos/FreeRTOSConfig.h`, `profiling/format_test.cpp`, `profiling/profile.h`, `profiling/tx_user.h` (the last four relative to the same platforms directory), plus `qualification/integration/final_physical/raspberry_pi/fixture/bridge.cpp`, `generated/echo_core.c` and `generated/echo_core.h` (the latter two relative to raspberry_pi). Review the exact diff and rerun `tools/build.sh format`. Compile/run the profiling format test using its documented C++20 warnings-as-errors command. Rebuild the changed Pi consumer against the pinned published packages and run its finite independent accounting checks on both ABI targets. Keep any newly built binaries distinct from campaign artifacts.

Bridge formatting changes `__LINE__` diagnostics and potentially stringified expression spacing; includes reorder and adjacent string literals are introduced. Token sanity checks passed, but do not claim identical binaries. Generated snapshots need an explicit documented post-generation `clang-format --style=file:/path/aether/.clang-format -i GENERATED/echo_core.c GENERATED/echo_core.h` step with formatter version; do not modify the published generator. A separate style-only commit preserves provenance. These changes alone do not justify repeating eight-hour physical qualification; any semantic change discovered during review needs its own decision.

The historical `qualification/integration/aeolus/run.py` archives caller-selected `--revision`, but pins old candidate Aether 2.0.0 SDK bytes. The current CMake requirement 0.1 is correct for separately tested published packages, but selecting a new fixture revision with that historical runner rejects its old SDK. Keep published support and clarify the README example as historical replay at exact revision `7cd0d42e6d49ec799fabc8cc226cd66cb72ffef6`, rather than `FULL_FIXTURE_COMMIT`; describe current published builds separately. Do not alter historical SDK pins or relabel old evidence. Actual package version-file probes confirm request 2 accepts and request 0.1 rejects the old SDK. See `/tmp/aether-final-b/observations/aeolus-runner-compatibility/REPORT.md`.

## Primary evidence

- `/tmp/aether-h743-physical/qualification/integration/final_physical/h743_b/evidence/finite.json`: exact manifests, counters, hashes, footprint, stacks, histograms and verification results.
- The same directory's `RESULT.md` and `published-content-comparison.json`: finite interpretation and runtime byte provenance.
- `/tmp/aether-final-b/accepted-*-run/`: immutable finite captures; `/tmp/aether-final-b/accepted-endurance/build/`: frozen endurance build.
- `/tmp/aether-final-campaign-01/`: supervisor specification and live/final lane evidence; completed lane evidence; cross-lane acceptance is recorded in the consolidated report.

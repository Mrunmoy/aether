# Physical H743 qualification result

**PASS within the scopes below:** eight finite mixed-workload profiles, one
FreeRTOS cache-ON campaign exceeding eight host-observed hours, separate generated
C99/Python UART interoperability, and eight finite native CPU-accounting profiles.
These results concern the actual H743 board and stated kernel/compiler/cache
profiles. They do not establish all-three embedded integration, DMA coherency,
production deployment guarantees, or an ecosystem performance ranking.

## Exact built identities

| Evidence | Built revision |
|---|---|
| Finite mixed workload, UART and endurance | `b8943fcf468fdfd87846f17a6a56eb38467eb73e` |
| Separate CPU profiling fixture | `f3878fe62d8e4daa631d60742c5171771c56748e` |
| Corrected host capture | `761b86437553497fa746e1545f0d3603ec800392` |

The later repository merge is not the identity of an executed binary. Exact ELF,
source, capture and result hashes are retained in the summaries. No release
binary was silently substituted or dependency repository modified.

## Finite mixed workload

[finite-summary.json](finite-summary.json) preserves measured values from the
private finite summary, omitting private locations and duplicated records. Its
historical endurance-status field describes that finite report only; the completed
campaign is independently recorded below. Each profile requested ten nominal
firmware seconds, with 128 matched primitive, 128 RPC and 128 publication samples.

| Profile | Completed rounds | Host START→STOP seconds | Result |
|---|---:|---:|---|
| baremetal-off | 1,998 | 10.140162 | PASS |
| baremetal-on | 1,998 | 10.027157 | PASS |
| freertos-off | 1,498 | 9.919941 | PASS |
| freertos-on | 1,998 | 10.031182 | PASS |
| threadx-off | 1,665 | 10.041301 | PASS |
| threadx-on | 2,498 | 10.037677 | PASS |
| zephyr-off | 999 | 10.029013 | PASS |
| zephyr-on | 1,000 | 10.134783 | PASS |

The caller serializes production channel, endpoint, RPC, publisher and ownership
operations. Handlers run once despite actual full response output and retained
retry; local cancellation/expiry and later responses are counted separately.
Publication uses independent subscriber queues, driven synchronously in this
fixture. Full queues reject before borrowing; lease rollback is not claimed.
Borrower retirement follows represented access quiescence, not forced task/DMA
revocation. Exclusive transfer, denied retirement, reclaim failure/retry and final
ownership accounting are exercised. ISR paths use native readiness primitives,
not Aether core methods.

An initial Zephyr cache-ON capture omitted START and 21 primitive records despite
receiving terminal PASS; it is retained as an unsuccessful attempt. A complete
retry supplies the accepted profile. A subsequent capture-load check passed.

Primitive comparisons use equal 32-byte/capacity-one same-task operations under
the common caller lock. They are not cross-task latency. RPC tick spans include
scheduling and intentional backpressure; DWT may stop during sleep. Copy counts
are selected source-derived logical movement, not bus traffic. Stack watermarks
are observations, not formal maxima. Non-Zephyr images use GCC 12.3.1 and Zephyr
GCC 15.3.1; compiler/kernel differences confound cross-platform comparisons.

## Physical endurance

[endurance-summary.json](endurance-summary.json) records the independently
recomputed terminal result, hashes and compact checkpoint observations.

| Measure | Result |
|---|---:|
| Host START→STOP seconds | 29679.735411815 |
| Host seconds after two-second reception margin | 29677.735411815 |
| Required host seconds | 28,800 |
| Nominal firmware seconds requested | 29,700 |
| Firmware elapsed ticks at 1 kHz | 29,700,109 |
| Completed rounds | 5,877,951 |
| Requests / handler executions | 23,511,804 / 23,511,804 |
| Successful responses | 11,755,902 |
| Local cancellations / expiries | 5,877,951 / 5,877,951 |
| Late responses | 11,755,902 |
| Response-full / retained retries | 5,877,951 / 5,877,951 |
| Shared-buffer deliveries / payload checks | 17,633,853 / 17,633,853 |
| Successful reclaims | 11,755,902 |
| Ten-second firmware checkpoints | 2,970 |
| Host capture checkpoints | 494 |
| Fault marker | 0 |

All terminal factors, monotonic checkpoint counters, complete sample inventories,
cache/IRQ identities, frozen verifier/ELF/source hashes and raw UART/JSONL alignment
passed. Partial checkpoints were not required to balance incomplete rounds.
Firmware checkpoint receive gaps were 9.917–10.063 s; host checkpoint gaps were
60.003–60.093 s. These are observed gaps, not timing guarantees. Firmware elapsed
ticks alone are not the eight-hour duration proof. This campaign qualifies the
serialized mixed workload, not eight-hour UART traffic or combined Aeolus/Ouroboros.

## Generated-contract physical UART

| Measure | Result |
|---|---:|
| Measured / total Copy handlers | 128 / 131 |
| Received and echoed notifications | 32 |
| Host TX bytes matched to firmware | 8,463 |
| RTT p50 / p95 / p99 / max, ms | 25.646 / 27.046 / 28.324 / 28.343 |
| RPC application bytes/s | 506.865 |
| Measured aggregate wire bytes/s | 4,149.960 |

This uses the actual C99 lite runtime and a local fixture schema generated with
production tooling, with version negotiation, byte fragmentation, CRC rejection
and incomplete-frame idle reset/recovery. The measurement is stop-and-wait RTT
including Python/OS, USB/UART and codec costs, not MCU CPU latency or saturation
throughput. All totals and driver/client/ELF hashes are in `finite-summary.json`.
No raw byte stream was retained for this separate test: payload and CRC validation
are supported by the hash-matched driver execution record. Flash-to-driver locking
was not atomic; the sole operator reported no interleaving, which offline review
cannot independently prove.

## Separate CPU-accounting profiles

[cpu-summary.json](cpu-summary.json) records eight physical passes of both the
full workload verifier and supplemental TIM2/native-accounting verifier. These
are later finite images, not changes to the endurance firmware.

| Profile | Host interval, s | TIM2 interval, s | Native non-idle estimate, % |
|---|---:|---:|---:|
| baremetal-off | 10.123032 | 10.085901 | 47.4895 |
| baremetal-on | 10.122844 | 10.083767 | 13.9639 |
| freertos-off | 10.023995 | 9.988676 | 61.4150 |
| freertos-on | 10.023533 | 10.085245 | 24.5877 |
| threadx-off | 10.022978 | 9.988560 | 62.8264 |
| threadx-on | 10.137046 | 10.084519 | 28.2758 |
| zephyr-off | 9.924439 | 9.988538 | 29.8000 |
| zephyr-on | 10.025268 | 10.085714 | 15.4000 |

The estimates have different meanings and must not be ranked as comparable exact
CPU utilization. Baremetal brackets WFI, including wake ISR/bracket costs, yielding
a lower estimate of active execution. FreeRTOS charges ISR time to the interrupted
task, including idle. ThreadX reports native idle and ISR intervals. Zephyr reports
native per-mille load; unavailable raw idle/ISR fields remain zero, not measured
zero. Instrumentation overhead is included. TIM2 and SysTick share HSI: configuration
and continuity checks do not calibrate the oscillator. Clock/readback and bounded
interval checks passed, with host/TIM2 agreement checked within the stated 250 ms
finite-run uncertainty. Earlier tick-sampling estimates are distinct and susceptible
to phase aliasing; none of these observations establish universal CPU overhead.

## Replay and retention boundary

Source interfaces and checks are in [workload](../workload/README.md),
[UART transport](../transport/README.md), [build helper](../platforms/build.py),
[capture helper](../host/run_board.py), [workload verifier](../workload/verify.py)
and [CPU verifier](../platforms/profiling/verify.py).

Raw captures, binaries, source/SDK archives, maps and complete validation records
are retained privately. This directory contains only compact summaries and hashes;
it is not a standalone raw-evidence bundle or a claim to have rerun the hardware.
No new remote publication or broad owner acceptance is implied by these results.

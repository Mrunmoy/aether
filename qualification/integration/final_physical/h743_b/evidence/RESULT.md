# Final combined H743-B finite qualification

All four physical cache-on profiles passed both the preserved Aether verifier and the independent combined verifier. This is finite qualification; continuous endurance results are recorded separately.

Fixture content identity: `a6b4c02cfb78eacc4a204980de9539433feb95b9f9806dae385298f7335f95b5`. `finite.json` retains exact published input identities, firmware/source/UART hashes, commands, stack observations, memory footprint, complete histogram bins and independent verification results.

| Profile | Host seconds | Mixed requests | Replies | Cancelled | Expired | Typed deliveries | Slow rejected | Unused producer/main stack bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| baremetal | 9.938229 | 13316 | 6658 | 3329 | 3329 | 9987 | 3329 | 11408 |
| freertos | 10.122155 | 13316 | 6658 | 3329 | 3329 | 9987 | 3329 | 3212 |
| threadx | 10.126042 | 13320 | 6660 | 3330 | 3330 | 9990 | 3330 | 3188 |
| zephyr | 10.123675 | 6660 | 3330 | 1665 | 1665 | 4995 | 1665 | 3376 |

Each profile additionally passed five separately accounted startup requests: two replies, one cancellation, one expiry and one transport failure. All five were collected once; five duplicate takes and one old-generation response were rejected. The channel drained, closed and reopened at generation two, and a fresh response completed. One real Aeolus deferred-work callback executed this check.

Every mixed round verified generated typed-topic encoding/decoding, independent partial fanout, Ouroboros cancellation/full/reclamation, Aether capacity-one ledger rejection, lease retirement/producer transfer and reclaim retry. The read reservation stayed live until all resources, producers, leases and pending reclaims were zero.

All-sample RPC histogram p50/p95/p99 bounds were 2–3 native ticks for baremetal/FreeRTOS/ThreadX and 4–7 ticks for Zephyr; bins cover every successful mixed response. Fanout histograms separately cover every full and partial publication. These are interval bounds, not precise percentile values or latency guarantees. The first 128 exact samples and aggregate maxima remain available.

## Native CPU and allocations

The separately instrumented final baremetal image reported 10,086,060 µs elapsed, 5,918,639 µs in the WFI bracket and 413,186 ppm (41.3186%) non-idle. The wake ISR is included in the WFI bracket; no exact active/idle/ISR decomposition is claimed. Ordinary 1 ms CPU samples alias strongly with this periodic workload. Other RTOS CPU figures remain sampled estimates. The separate CPU profile also passed all typed, recovery and histogram checks.

All six final images (four profiles, CPU profile, prepared endurance) had empty guarded allocation/exception/atomic-symbol review lists. Allocation wrappers fail guarded C allocation calls; absence of linked symbols alone does not exclude custom allocation. Zephyr Newlib arena reservation is not equivalent to measured allocation.

## Reproducibility and retained development failures

The host mixed fixture passed 1,000 rounds, including histogram coverage beyond the first 128 samples; 22 independent verifier tests passed. Pi-workstream read-only review covered typed ownership and histogram accounting; its two verifier findings were corrected before final acceptance.

Superseded inputs and raw evidence remain under `/tmp/aether-final-b/`. Initial `baremetal-dev` failed compilation on an incorrect Aeolus result-field name; `baremetal-dev2` failed linking global destruction registration and was corrected to caller-owned placement construction. `baremetal-event-run1` retained a 45-second stalled capture after one server request: the original polling fixture needed explicit bounded readiness continuation. All later final runs used that continuation. Pre-typed/pre-histogram finite evidence is retained separately and excluded from this final table.

Large Zephyr dependency archives may be losslessly gzip-compressed after building, with duplicate extracted directories removed. Decompression restores the original archive bytes and manifest SHA-256. Firmware, maps, sources, input packages, logs and capture evidence are retained.

## Scope

B covers the combined published runtime, generated typed RPC/topics, native ISR/executor/RTOS behavior and logical failure/recovery. Physical external B transport reset/cable interruption is not part of this workload. Separate A-side USB/DMA and Pi-to-B UART results must be cited independently. Encoded transport ownership is zero-copy; typed serialization/materialization sizes are recorded separately and are not load/store traffic. All executor roles run on one producer context; the second native task parks. The application is not tickless.

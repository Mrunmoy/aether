# Final physical integration qualification

## Outcome — 13 December 2026 (Australia/Sydney)

The four-lane continuous physical integration campaign passed independent terminal
verification. All lanes ran concurrently for more than eight hours, using actual
H743-A, H743-B, Raspberry Pi 2B and Raspberry Pi 3B+ hardware. The supervisor's
conservative confirmed process overlap is **29,671.121894 seconds** (8 h 14 m 31 s).
Repeated independent progress observations span 29,496.602212 seconds; subtracting
the monitor's entire 180-second staleness allowance still leaves 29,316.602212 seconds.
Process liveness alone is not the acceptance criterion: separate raw-stream,
terminal accounting, duration, ownership and latency checks passed for every lane.

This supplements the unchanged standalone qualification at `5d088f0`, including
its 23,511,804-request successful campaign. That completed endurance was not repeated.
The campaign used clean qualification revision
`078e6f48ec587978a531dc8eee4069dfe1d06cf2`; firmware source identities are separately
recorded below. Later formatting and documentation changes do not relabel those
frozen sources or executed binaries. No dependency repository was modified, and
Aether still has no mandatory Aeolus, Ouroboros, network-stack or RTOS dependency.
No push, tag or release was performed.

## Continuous campaign accounting

| Physical lane | Host-monotonic seconds | Accepted requests | Successful replies | Cancelled | Expired |
|---|---:|---:|---:|---:|---:|
| H743-A native USB / DMA1 | 29,700.009974 | 6,089,090 | 6,089,090 | 0 | 0 |
| H743-B combined bare metal | 29,683.955802 | 39,177,332 | 19,588,666 | 9,794,333 | 9,794,333 |
| Pi 2B ARMv7 / 32-bit | 29,700.014482 | 19,367,580 | 18,157,106 | 605,237 | 605,237 |
| Pi 3B+ AArch64 / 64-bit | 29,700.011351 | 29,263,927 | 27,434,931 | 914,498 | 914,498 |

B's independent UART START-to-STOP observation, less the required two-second
reception margin, exceeds eight hours. Its 29,700,109 firmware ticks are not
substituted for host wall duration. Pi wall clocks were skewed; all duration gates
use monotonic clocks. All four processes exited zero. The 30 frozen input hashes
still matched after completion. The archive was freshly extracted, all 51 file
hashes checked, and all four workload verifiers passed again on the extracted data.

A reconciles 12,178,180 actual DMA transfers, 6,089,090 software reservation
cancellations, 12,178,180 device-owned cancellation rejections and 6,089,090 read
reclaims, with intact sentinels and two free slots. Eight scheduled USB controller
disconnect/re-enable events recovered; measured host reopen intervals were
1.477388–1.701227 seconds. B reconciles 29,382,999 typed deliveries, 9,794,333
independent slow-subscriber rejections, matching reservation/resource exhaustion
and reclaim counts, and zero final ownership. Late responses are exactly
19,588,666 on B, 1,210,474 on Pi 2B and 1,828,996 on Pi 3B+. Pi published/reclaimed
reservation counts equal accepted requests; typed notifications equal the latter
two late-response counts by the fixture's every-sixteenth-request schedule.

B's separate startup transport-failure/recovery scenario accounts for five accepted
requests as two replies, one cancellation, one expiry and one transport failure;
all five are collected once, duplicate collection is rejected, and an old-generation
response is rejected. These five are reported separately from its endurance table.

## Physical transport and platform coverage

A uses the native MCU USB device connection and Zephyr CDC ACM driver. Each Copy
performs two real DMA1 memory-to-memory transfers through aligned, cache-line-isolated
Ouroboros reservations with cache maintenance and memory sentinels. These are not
USB-controller DMA transfers, and the full RPC path is not end-to-end zero-copy.
Recovery is a real USB controller soft disconnect/re-enumeration during a partial
frame, not manual cable removal or a DMA bus-error recovery test. Its firmware is
serialized polling and this USB/DMA image is qualified on Zephyr.

B runs the published implementations of all three libraries in one application.
Actual cache-enabled finite executions passed on bare metal, FreeRTOS, ThreadX and
Zephyr; the continuous B lane is bare metal. A single Aeolus owner dispatches
bounded readiness callbacks, absolute periodic deadlines and ISR notifications;
this is not a tickless nearest-deadline scheduler. Generated typed topics operate
on shared payload reservations, with independent subscriber pressure and exact
ownership transfer. Encoding/decoding still performs copy work: the campaign
records 626,837,312 encoded and 1,704,213,942 decoded typed-value bytes. B's recovery
is logical transport generation recovery; physical USB recovery belongs to A.

Both actual Pis passed 24 native Aether tests, an installed IPC consumer, and the
separate Aether/Aeolus two-process shared-memory/native-IPC fixture. Their continuous
all-three-library services use generated C99/Python bindings over an application
SSH stdio carrier, actual bounded Aeolus dispatch and Ouroboros reservations.
Finite Pi-to-Pi and each-Pi-to-each-H743 exchanges also passed with exact raw byte
accounting. Ubuntu mediates these SSH/USB/UART paths. No direct physical MCU-to-MCU
connection, native Aether TCP stack or sustained eight-hour Pi-to-MCU mesh is claimed.

Detailed per-platform results: [H743-A](h743_a/FINAL_REPORT.md),
[H743-B](h743_b/FINAL_REPORT.md), [Raspberry Pis](raspberry_pi/FINAL_REPORT.md).

## Measurements and limits

A's independently recounted 6,089,090 raw RTT samples give exact nearest-rank
p50/p95/p99 **3.804373 / 5.199587 / 6.597462 ms**, maximum **40.990965 ms**.
Its throughput is about 205.02 replies/s, including checkpoint and recovery time.
B's all-sample RPC histogram places p50/p95/p99 in **2–3 ticks** (nominal 1 ms/tick),
with an exact maximum of 110 ticks; successful reply throughput is 659.91/s by
host elapsed time. Its full/partial synchronous fanout percentile bins are
2,048–4,095 / 1,024–2,047 DWT cycles. These measure local publication calls,
not remote consumer latency. First-128 exact samples are kept separately from
all-sample histograms; neither is misrepresented as the other.

Pi latency histograms cover every successful reply and retain inclusive log2
microsecond bins. Pi 2B p50/p95/p99 lie in 1,024–2,047 microseconds; Pi 3B+ p50
lies in 512–1,023 and p95/p99 in 1,024–2,047 microseconds. SSH, host scheduling,
framing and generated decoding contribute; these are workload observations,
not isolated library benchmarks or performance comparisons between equivalent loads.

A's 8,192-byte main stack had at least 7,264 sentinel bytes unused; B's 16,384-byte
client stack had 11,360 unused. These are observed high-water values, not worst-case
proofs or measurements of all interrupt/kernel stacks. Native Linux stack high-water
marks were not measured. Pi service peak RSS was 3,692 / 4,464 KiB, with pipeline
objects 832 / 960 bytes. Detailed host/service CPU seconds, RSS and firmware
text/data/bss are retained in the lane reports and raw results.

A's busy-polling idle-hook estimates range 983–1,000 per mille non-idle. B's
1.0698% SysTick residency sample strongly aliases its workload and must not be
reported as exact utilization. A separate finite native timer/WFI profile estimates
413,186 ppm non-idle; protected-step cycle fractions overlap other instrumentation
and are also not CPU utilization. Pi process CPU excludes SSH/kernel-wide work.
Scoped hot-path allocation audits report zero; this does not claim process-wide,
Python, kernel or arbitrary allocator freedom. Per-lane reports define every scope.

## Published package provenance and owner review

| Package | Exact release revision | Downloaded source/package SHA-256 |
|---|---|---|
| Aether 0.1.0 | `9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16` | `b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2` |
| Aeolus 0.1.1 | `4c814b9c87195cea27483d6d28d1f1d6dbcb6892` | `e83444cc87466b129838ffc3f8e72433de365602393ef7a977754118e254f77c` |
| Ouroboros 2.0.0 | `a5898f9649e13f479b29794aad7531c5f0e270c9` | `df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073` |

Publisher checksum files and an independent tag/source-content comparison are
retained. Matching a live tag/checksum is not a signing or immutable-release claim.
Aether/Aeolus were rebuilt from these exact published archives for incompatible
ARM/RTOS/compiler ABIs; Ouroboros uses published headers. The Linux owner-review
checks additionally use the extracted published Aeolus binary. A's ELF is
`20e9a1a39716341dbb7b3ce365c38f67143cf24060cd322333ac5ff5f429f7cd`,
from fixture `9c159d6ed51e5e154d125df912225d64f28d858c`. B's ELF is
`2b94921d9557532438a20e5c9f1b9cc671622b676c8d329f3b732e472ca10d4c`,
with frozen content identity `a6b4c02cfb78eacc4a204980de9539433feb95b9f9806dae385298f7335f95b5`.
Pi binary hashes and exact build commands are retained in their manifests.

Both original Aeolus owner findings are **resolved in published 0.1.1**:
absolute waits recompute remaining time after EINTR; wake writes retry EINTR,
account for EAGAIN coalescing and expose fatal errors. Seven unchanged Linux reactor
tests against the published binary and three independent write-fault cases passed.
See [reproducible review](aeolus_review/README.md).

Two package portability limitations remain, without dependency edits: Ouroboros's
header-only version metadata rejects ARM32 because of a 64-bit pointer-size check,
so Pi 2B explicitly imports verified headers and asserts version 2.0.0; Aeolus's
ARM32 static epoll consumer requires explicit `libatomic` because the export omits
that transitive link. These accommodations are not successful unmodified ARM32
package discovery. The historical Aether/Aeolus runner intentionally pins an older
candidate SDK; its replay instructions now pin the matching historical fixture,
while current published 0.1.0 integration uses the current CMake requirement.

## Canonical regression checks

The preserved runtime baseline passed `python3 build.py -t`: **30 CTests,
139 generator tests and 16 stream tests**. The canonical operations debug, release,
clang, sanitizers, consume, noalloc, examples, ipc, native, hosted, byte-stream and
tsan passed from an isolated baseline archive. Initial sandbox IPC permission
failures and their successful host retry are retained. No new macOS/Windows
execution is claimed by this Linux matrix. Supervisor timing/failure tests and
combined-firmware verifier rejection tests passed separately.

Formatting cleanup and its final validation are recorded in
[regression results](regression/README.md). Five inherited standalone fixture files
and three new Pi fixture/generated files required formatting. The original
standalone commit and campaign binaries remain preserved; post-format finite
validation is separate from their endurance evidence.

## Installed-package checks

All **63 distinct installed-package commands** passed using fresh, verified SDK
extractions: core, C99, shared memory/sender, Linux IPC/service, hosted C/IPC,
byte stream, generated contracts and Python. Both C and C++ consumers linked with
all five ARM SDK profiles; two Cortex-M0 consumers ran in QEMU. Cross-linking and
emulation are not physical execution. The initial wrong-directory Python import
failure and corrected run are retained. Exact commands, hashes and scope are in
[regression evidence](regression/README.md).

## Evidence and reproduction

[Evidence index](evidence/README.md) describes the lossless campaign archive,
per-file inventories, independent verification, package provenance, frozen build
records, finite runs and failed development attempts. The campaign ran from
`/tmp/aether-final-campaign-01`; durable local retention is through the committed
archives and Git history, not reliance on `/tmp` surviving reboot. Reproduction
uses the lane READMEs and exact frozen revisions. Replaying evidence needs no
hardware; rerunning physical workloads requires exclusive allocation of the
specified boards. The final report preserves unsuccessful attempts separately;
none contributes accepted duration.

## Hardware relinquishment

See [hardware release record](evidence/hardware-release.json) for final ownership,
handle/process checks and the firmware left on each MCU. No FK407, NUCLEO-F746ZG,
PYNQ-Z2 or ZedBoard was accessed. All qualification changes and retained artifacts
remain local on `codex/h743-physical-qualification`; publication requires separate
owner authorization.

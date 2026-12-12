# H743-A final physical USB/DMA qualification

**PASS within the stated scope.** The closed campaign completed **29700.009974053013 host-monotonic seconds** (8 hours 15 minutes), excluding startup and negotiation, with **6,089,090 successful Copy RPCs**, **12,178,180 physical DMA transfers**, and **eight native USB recovery events**. Independent terminal, wire-accounting, raw-UART alignment, hash and all-sample latency audits passed. This report concerns H743-A; the consolidated report records concurrent B/Pi overlap, archival and formal hardware relinquishment.

The completed standalone qualification at `5d088f0`, including 23,511,804 requests, remains preserved and was not repeated.

## Terminal accounting and duration

| Measure | Observed |
|---|---:|
| Host start / stop monotonic seconds | `568051.113196525` / `597751.123170578` |
| Host workload elapsed seconds | 29700.009974053013 |
| Required minimum / planned interval | 28,800 / 29,700 seconds |
| Copy requests / successful responses | 6,089,090 / 6,089,090 |
| Typed notes delivered and echoed | 1,522,280 |
| Stats requests / Finish requests / negotiation | 495 / 1 / 1 |
| Total framed RPC requests including those controls | 6,089,587 |
| Local RPC cancellation / expiry | 0 / 0 in this transport lane |
| Physical DMA1 transfers | 12,178,180 |
| Software reservation cancellations / completed read reclaims | 6,089,090 / 6,089,090 |
| Device-owned cancellation rejections | 12,178,180 |
| Native USB disable/re-enumeration recoveries | 8 |
| Device received wire bytes, including Finish request | 386,678,600 |
| Device transmitted wire bytes before Finish response | 411,055,552 |
| Parser rejections / partial-frame idle resets / TX would-block observations | 0 / 8 / 0 |
| Host checkpoints / firmware metric checkpoints | 495 / 495 |
| Firmware DMA records including terminal | 496 |
| Final sentinels / free ring slots | PASS / 2 of 2 |

The 29,700.007295908-second **last checkpoint** is not the terminal interval; the latter is 29700.009974053013 seconds. Firmware ticks are not used as proof of elapsed wall time. All 6,089,090 Copy operations have one completed response and two completed physical DMA operations. Every accepted typed note is echoed exactly once. The eight deliberately partial envelopes do not invoke Copy handlers.

The independent supplemental audit derived wire sizes from the hash-verified generated schema: negotiation 48/52 request/response bytes, Copy 52/56, note 46, Stats 42/84 and Finish 42/84. It reproduced **every checkpoint's wire-byte counters**, then the final totals above, including eight 20-byte incomplete envelopes. Final TX accounting intentionally excludes the Finish response and ASCII terminal. That same audit matched all 1,043 raw UART lines to the timestamped JSONL; 32 preboot lines were retained and excluded from this campaign.

## Latency, throughput and resource measurements

| Metric | Observed |
|---|---:|
| Exact nearest-rank RTT p50 | 3.804373 ms |
| Exact nearest-rank RTT p95 | 5.199587 ms |
| Exact nearest-rank RTT p99 | 6.597462 ms |
| RTT maximum / minimum | 40.990965 / 3.089582 ms |
| RTT arithmetic mean | 3.965302125 ms |
| Raw samples / raw bytes | 6,089,090 / 48,712,720 |
| Copy throughput including notes, Stats and recovery | 205.019796469 requests/s |
| Host CPU time | 3218.711214405 seconds |
| Host CPU-time / elapsed ratio | 10.837408% of one core |
| Peak sampled host RSS | 18,908 KiB |
| Firmware non-idle CPU observations | 983–1000 per mille |
| Main-stack free sentinel observations | 7264–7276 of 8,192 bytes |
| Wrapped allocation calls | 0 |
| Linked text / data / bss | 48,708 / 635 / 19,798 bytes |
| Partial-frame send to reopened native port | 1.477388308–1.701226964 seconds |
| UART-observed disable-to-re-enable marker interval | 1.003816134–1.011844927 seconds |

Exact latency ranks are `ceil(N*p/100)`, one-based, without interpolation. The independent bounded-memory audit read **all 6,089,090 uint64 little-endian samples**, verified their count and exact maximum, and recomputed both exact nanosecond quantiles and the driver's 1-microsecond histogram summaries. The online bounds (3.805, 5.200 and 6.598 ms) agree; no sample entered the overflow bucket. Raw latency SHA-256 is `518224dc58fb2ddc6b5c5098f19cba58d6428cb24377e89b8bacecfbb7de1efe`.

RTT includes Ubuntu/Python scheduling, fragmented writes, native USB, firmware processing and generated response validation. It is not one-way, MCU-only or DMA-only latency. One outstanding Copy limits this to stop-and-wait traffic, not saturation throughput. Recovery timing is explicitly partial-frame-send-to-port-reopen; successful continued Stats/Copy traffic establishes service recovery, but the reopen value is not a separately measured first-successful-RPC latency. UART marker intervals are receive-timestamp observations, not electrical-analyzer measurements.

The busy-polling firmware is intentionally runnable; 983–1000 per mille is whole-fixture non-idle residency, not intrinsic Aether CPU overhead. Stack values concern the main thread only and are sentinel observations, not worst-case guarantees or all-kernel/ISR stack measurements. Linker text/data/bss are not a complete total of available or reserved memory: retain the map/configuration, including Newlib's arena. Host sampled RSS is separate from inherited process high-water RSS.

Allocation guards cover libc malloc/calloc/realloc/free/aligned_alloc/posix_memalign and Zephyr k_malloc/calloc/realloc/free. A successful terminal establishes zero calls reaching those wrappers; this is not an assertion about every custom allocator, inlined allocator or every heap/slab API. The kernel heap is configured zero. TX stall observations were zero; deliberate physical USB FIFO saturation was not qualified by this lane.

## Exact provenance and physical identity

Only allocated H743-A was programmed: probe `1029`, silicon UID `00170035-3033510E-31373838`. The native USB endpoint is `/dev/serial/by-id/usb-Aether_Aether_H743-A_Qualification_383033510E00170035-if00`. The debug probe's USART channel is separate evidence I/O. OpenOCD used 100 kHz connect-under-reset, verified UID, then programmed and verified at 1 MHz.

| Artifact/input | Exact identity |
|---|---|
| Firmware fixture revision | `9c159d6ed51e5e154d125df912225d64f28d858c` |
| Fixture archive SHA-256 | `d8248f0e672d39653fec11c5fc317ddc7699861f189fe747748c77d63fe1d8e4` |
| ELF SHA-256 | `20e9a1a39716341dbb7b3ce365c38f67143cf24060cd322333ac5ff5f429f7cd` |
| Map SHA-256 | `5fd16995f689f145628cea148ef27b1ce482f509fbb52cd7130763c0957b0810` |
| Configuration SHA-256 | `23422cf8c438248318e6bb201e2e0d5acef43a691df167707db7038ed1c6e45d` |
| Published Aether v0.1.0 source revision | `9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16` |
| Published Aether source package SHA-256 | `b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2` |
| Published Ouroboros v2.0.0 package SHA-256 | `df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073` |
| Zephyr revision | `4c6971ba90a3231092758d876d03f8d73b41554e` |
| CMSIS revision | `512cc7e895e8491696b61f7ba8066b4a182569b8` |
| CMSIS 6 revision | `b2dfbe1a20bbd49c2d2c605073799671074bbb30` |
| STM32 HAL revision | `02baa06ccea3304d1f65ec6550c68e5e300fcc58` |
| Generated Python binding SHA-256 | `72b7f2f358f2c9a203590a616a6dceabc4d21b3089f92bf1c4ec50db69a5bed4` |
| Captured raw UART SHA-256 | `931630f4c9d3257608fbee8a730f1faab5c28e6ea19015a3a7d4c2ca1df9511b` |

The build used Arm GNU 15.3.Rel1, Zephyr softfp configuration and CMake 3.31.6. It verified 42,061 Zephyr, 56 CMSIS, 793 CMSIS 6 and 8,384 HAL files against retained exact-revision archives. Aether was rebuilt from its actual downloaded published source package to match this toolchain/configuration. The published precompiled M7 archive uses GCC13.2.1, soft float and Generic configuration; no observed link failure of that archive is claimed. Ouroboros came from its published header-only package. Dependency repositories were not modified.

The separately frozen host-script hashes are in `lane-manifest.json` and the supplemental audit. The audit rehashed 14 firmware, source archive, package, map/configuration, host script, generated-binding and raw-UART inputs successfully. These identities distinguish actual executed firmware from later host-supervision/report commits.

## Scope boundaries

Actual native USB2 FS communication uses the MCU PA11/PA12 controller and pinned Zephyr CDC ACM stack, not the probe UART bridge. Each generated Aether C99 Copy handler performs two real DMA1 memory-to-memory transfers through published Ouroboros reservations. Successful completion requires transfer-complete and hardware EN clear. AXI SRAM reachability, 32-byte alignment, isolated cache lines, boot cache state 3, software cancellation, device-owned cancellation rejection, reclamation and adjacent memory sentinels are checked. Sentinels are cleaned initially and invalidated before comparison. Partial-line invalidation is rejected.

The controller is deliberately soft-disconnected for approximately one second and re-enabled. The host observes disappearance/re-enumeration and continues the same session after partial-frame recovery. This does not claim manual cable removal, USB power loss, forced DMA revocation or successful recovery from an injected DMA fault. DMA operations are DMA1 memory-to-memory, **not USB-controller DMA**. Request staging and response extraction copy payloads, so the complete RPC path is **not end-to-end zero-copy**.

Only Zephyr is exercised by this A image. Aeolus, asynchronous cancellation/expiry, deadlines, independent subscriber backpressure, bounded exhaustion and the full bare-metal/FreeRTOS/ThreadX/Zephyr combined deployment matrix are separate H743-B evidence. No mandatory ecosystem dependency was added to production Aether.

Both physical Pis also completed finite generated-client exchanges through an Ubuntu SSH/native-USB relay to A, each with 35 Copy handlers and exact 2,367 inbound/2,557 outbound relay bytes. Those are host-mediated paths, not direct MCU-to-MCU links, and finite cross-device sessions are not described as eight-hour Pi-to-MCU traffic. The user's requested concurrent independent transport/distributed-host lanes are consolidated by the consolidated overlap audit.

## Finite qualification and unsuccessful evidence

The same frozen ELF first passed 65.006232478 host seconds, 11,980 Copy requests, 23,960 DMA transfers and six recoveries with independent verification. Raw finite evidence remains at `/tmp/aether-final-a/final-preflight/`; compact copies and hashes are in the repository's `h743_a/evidence/` subtree. The separate offline finite latency audit also passed all 11,980 samples.

Initial flash backup SHA-256 is `a73e02566561a9baa7db38705823f607f1758b61b21453a7d0db8185bbca3437`, retained at `/tmp/aether-final-a/initial/flash.bin`. A failed 1 MHz probe-examination attempt before programming remains at `/tmp/aether-final-a/usb-run-02/flash.log`; the qualified connect-under-reset procedure resolved it. Preliminary candidate runs remain distinct from frozen acceptance. Candidate run01 inherited an inaccurate `physical_uart` label despite its explicit native USB endpoint; final evidence correctly labels `physical_native_usb_dma`.

## Independent verification and retention

All three final checks passed:

1. `final-verification/terminal.json`: eight-hour duration, flashed/built/host ELF identity, cache-enabled boot, successful terminal, DMA arithmetic, stack/CPU/allocation records and latency inventory.
2. `final-verification/latency.json`: complete raw-sample recount, exact quantiles/max, online histogram agreement, raw/result/script hashes and input stability.
3. `final-verification/supplemental.json`: all 495 checkpoint and terminal wire totals, notification policy, eight recovery events, ownership/metrics, raw UART ↔ JSONL alignment, and 14 independently rehashed identities.

The reproducible audit scripts and their logs are retained in `/tmp/aether-final-a/final-verification/`. `campaign-artifact-inventory.json` hashes all 17 closed A campaign files; `build-artifact-inventory.json` hashes 14 essential frozen build/source/tool artifacts. These inventories refer to original paths; they are retained alongside the archive path mapping.

Retain these complete groups: `/tmp/aether-final-campaign-01/h743_a/`, `/tmp/aether-final-a/frozen-9c159d6/`, `/tmp/aether-final-a/final-verification/`, the initial backup, finite preflight, unsuccessful attempts and eight independent hourly observations. The report and compact manifests alone are not a complete raw-evidence bundle. Root handles durable archival, consolidated overlap acceptance and formal hardware release separately. This lane report does not substitute for those consolidated records. This final verification accessed files only and did not open hardware or modify frozen inputs.

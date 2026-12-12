# Final Raspberry Pi physical integration qualification

Both Pi endurance lanes passed their frozen independent verifiers and a separate
offline accounting/metric reconciliation. Each ran continuously for 29,700
host-monotonic seconds. The four-lane supervisor records a conservative confirmed
process-liveness overlap of **29,671.121893508 seconds**, exceeding eight hours.
Application progress is supported by the lane counters and independent verifiers,
not inferred from supervisor liveness alone.

Campaign fixture: `078e6f48ec587978a531dc8eee4069dfe1d06cf2`.
Campaign evidence: `/tmp/aether-final-campaign-01`.
Independent Pi evidence: `/tmp/aether-final-pi/final-verification`.

## Platforms and published provenance

| Platform | Physical identity | Native ABI and tools |
| --- | --- | --- |
| Pi2B | Raspberry Pi 2 Model B Rev 1.1, `pi-2b-01.local` | ARMv7/armhf, 32-bit Raspbian 13.4, GCC 14.2.0 |
| Pi3B+ | Raspberry Pi 3 Model B Plus Rev 1.4, `pi3b-plus-01.local` | AArch64/arm64, 64-bit Debian 13.7, GCC 14.2.0 |

Existing SSH connectivity performed automated deployment and evidence collection.
Pi2 CMake was privately staged from apt-checksummed packages; no system package or
clock changes were needed. Monotonic measurements avoid the observed Pi/archive
wall-clock skew.

Aether 0.1.0 (`9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16`) and Aeolus 0.1.1
(`4c814b9c87195cea27483d6d28d1f1d6dbcb6892`) were compiled natively from their actual
downloaded, checksum-verified published source archives. Their precompiled Linux
x86-64 archives were not misrepresented as ARM binaries. Ouroboros 2.0.0 uses the
published header-only archive at release revision
`a5898f9649e13f479b29794aad7531c5f0e270c9`.

The independent provenance audit confirms live tag identities, publisher checksums,
exact version metadata, 750/750 Aether source files, 138/138 Aeolus source files,
and all 11 Ouroboros public headers against the exact commits. Its two installed
documentation files also match. Generated CMake package outputs are not direct Git
blobs. Full archive hashes and per-header checks are retained at
`/tmp/aether-final-provenance/independent-audit.json`.

Consumer limitations remain explicit:

- Ouroboros's header-only ConfigVersion incorrectly rejects 32-bit pointer size.
  Pi2 directly consumes the unchanged verified headers with an exact 2.0.0 static
  assertion. Pi3 uses the original exact-version package configuration.
- Aeolus's ARM32 epoll atomics require explicit application linkage to `libatomic`,
  absent from its exported static target. Failed and corrected link logs remain.
- The historical Aether/Aeolus fixture intentionally targeted an earlier candidate
  SDK version 2. Its separate qualification copy requests release 0.1.0. This is
  a historical fixture adaptation, not an unconditional current package defect.

No dependency repositories were changed, and these optional consumers introduce
no mandatory Aeolus, Ouroboros or network-stack dependency into Aether.

## Endurance results

| Measure | Pi2B | Pi3B+ |
| --- | ---: | ---: |
| Verified elapsed seconds | 29,700.014481751 | 29,700.011351252 |
| Submitted requests | 19,367,580 | 29,263,927 |
| Successful responses | 18,157,106 | 27,434,931 |
| Cancelled | 605,237 | 914,498 |
| Expired | 605,237 | 914,498 |
| Classified late responses | 1,210,474 | 1,828,996 |
| Typed notifications | 1,210,474 | 1,828,996 |
| Explicit TX backpressure rejections | 19,367,580 | 29,263,927 |
| Host-to-Pi protocol bytes | 1,062,796,012 | 1,605,858,068 |
| Pi-to-host protocol bytes | 1,140,266,336 | 1,722,913,780 |
| Accepted requests/s | 652.107 | 985.317 |
| Successful responses/s | 611.350 | 923.735 |
| Host checkpoints | 2,970 | 2,970 |
| Remote checkpoints | 4,729 | 7,145 |
| Longest host checkpoint gap, seconds | 10.009391118 | 10.008252033 |

For each host, submissions equal successful responses plus cancellation plus
expiry. Late responses equal cancellation plus expiry. Every submission also
matches one remote Ouroboros publication, reclamation, software-reservation
cancellation, full-ring rejection and bounded Aeolus dispatch. Terminal handler
and notification counts match exactly. The separate reconciliation checks the
deterministic cancellation/expiry schedule, every histogram's nonnegative and
monotonic buckets, cumulative CPU observations, complete 4,096-request remote
checkpoint cadence and unique terminal records.

## Latency and resources

Quantiles below are measured bucket intervals, not fabricated exact percentiles.
Successful RPC RTT includes generated codecs, fragmented I/O, SSH, network/OS
scheduling and Pi execution. Cancelled/expired calls do not enter this RTT sample
population. Intervals are lower-inclusive and upper-exclusive.

| Successful RPC RTT | Pi2B | Pi3B+ |
| --- | --- | --- |
| p50 | 1.024–2.048 ms | 0.512–1.024 ms |
| p95 / p99 | 1.024–2.048 ms | 1.024–2.048 ms |
| p99.9 | 4.096–8.192 ms | 4.096–8.192 ms |
| Highest observed bucket | 65.536–131.072 ms | 32.768–65.536 ms |

All 32 campaign-wide histogram bins are retained in `reconciliation.json` and the
original checkpoints. Bucket zero includes sub-microsecond quantization; bucket
31 is saturating. Counts exactly match all successful responses.

| Resource observation | Pi2B | Pi3B+ |
| --- | ---: | ---: |
| Pi service user+system CPU, seconds | 4,008.366954 | 2,412.305051 |
| Pi service CPU / one core over host elapsed | 13.496% | 8.122% |
| Pi service peak RSS, KiB | 3,692 | 4,464 |
| Fixed pipeline object bytes | 832 | 960 |
| Audited reservation/dispatch allocation calls | 0 | 0 |
| Ubuntu Python user+system CPU, seconds | 8,347.052796 | 11,525.147548 |
| Ubuntu Python CPU / one core over elapsed | 28.105% | 38.805% |
| Ubuntu Python terminal VmRSS, KiB | 18,744 | 19,420 |
| Ubuntu Python peak RSS, KiB | 22,528 | 22,528 |

CPU fractions are process CPU time divided by the verified host duration; remote
CPU includes service initialization and shutdown. Ubuntu figures exclude its SSH
subprocess. RSS is not allocator live bytes. These concurrent workloads are not
isolated library benchmarks. The allocation audit covers directly linked
malloc/calloc/realloc and ordinary new/new[] only while reservation/dispatch runs;
it excludes initialization, aligned allocation, shared-runtime hidden calls,
Python, SSH and kernel allocations. Zero audited calls is not process-wide
allocation freedom. Actual Linux stack high-water was not instrumented.

## Finite physical and native coverage

Both Pis passed 24/24 native Aether tests and 1/1 installed IPC consumer tests.
The separate actual Aeolus two-process fixture passed baseline and executor modes
with asynchronous RPC, shared memory, deadlines, bounded pressure and fd recovery.
Final three-package preflights passed 6,398 Pi2 requests and 10,142 Pi3 requests.

Pi2 → Ubuntu SSH relay → Pi3 passed 32 generated RPCs and eight notifications,
with 2,080 request-direction bytes and 2,212 response-direction bytes. Each Pi
also passed separate host-mediated sessions to H743-A native USB and H743-B probe
UART: 35 Copy handlers (32 measured), eight notifications, 2,367 TX / 2,557 RX bytes
per session, including CRC rejection and partial-frame recovery.

The B UART image is an Aether-only distributed fixture, separate from combined B.
Its fresh downloaded-source build reproduces the previously qualified ELF exactly:
`e6641a4f320214f9efa5e1c193afa797b2944f2a470a0c0d89dfc16f804bc931`.
Standalone eight-hour qualification was preserved and not repeated. SSH is an
application-provided byte carrier; these routes are not direct physical Pi/MCU or
MCU/MCU connections and establish no new native Aether networking capability.

Pi endurance uses one continuous SSH-carried session per host. It does not measure
SSH reconnection latency. Native IPC recovery is finite evidence; physical USB
recovery and MCU stack sentinels belong to their separate MCU workstreams.

## Identity, independent verification and cleanup

Both frozen `verify.py` commands completed successfully against the final lane
directories. `final-verification/reconcile.py` independently reconstructed
accounting, histograms, metric observations, remote checkpoint cadence and the
supervisor's conservative overlap. All 30 spec-input hashes matched at the
post-run audit before source formatting. Full observations and verifier stdout
are retained in `final-verification`.

Read-only SSH verified unchanged campaign binaries:

- Pi2: `83797ff2c0df9597e5880e7f6508ccb73a26796ee7e1222340778f7d8b250d86`.
- Pi3: `a8b627ad7497a31e80e3500260a69def946f64c7087c01980f0b95b04e0ba188`.

No process referencing the campaign qualification directories remained on either
Pi. All verification SSH sessions closed. The Pis were used only for the separate finite formatting check below after
endurance, then relinquished after its independent cleanup check. Final hardware
release and archive delivery are recorded in the consolidated report.

## Separate post-campaign formatting validation

After archival, bridge.cpp and generated echo_core.c/h were formatted with
clang-format 23.1.0. The explicit post-generation command uses the repository's
`.clang-format`. README now explains the historical candidate version pin.

New builds used `/tmp/aether-final-postformat` on both Pis with the original
installed dependencies read-only. A separate temporary runner changed only the
remote path; it did not overwrite frozen source, binaries or campaign results.
Independent finite results passed: Pi2 6,379 requests over 10.008614869 seconds;
Pi3 10,134 over 10.003718491 seconds, both with exact terminal accounting and zero
scoped audited allocations. New hashes are:

- Pi2: `068606ccb6a6d385e1729fcdb708a5c91a027958830b4f72d33a30fad0abc975`.
- Pi3: `6a6db6b2c97d0e6967dc9d54666cd1302c4ec9a4ce72649307d36f437b8bc5ce`.

The diagnostic/include formatting changes produce distinct binaries; their finite
results do not inherit the old binary's endurance claim. Both frozen binary
hashes remained unchanged, no qualification processes remained, and all SSH
sessions closed. Evidence is `/tmp/aether-final-pi/post-format-validation`.

## Evidence delivery

Retain the complete archived campaign, both lane manifests/checkpoints/remote
stderr and terminal verifier outputs, this independent reconciliation, exact
release/fixture/build archives and hashes, failed initial package builds, finite
raw UART records, and post-format evidence. Durable
archive inventory/hash verification is recorded in the final consolidated report. The
requested Pi functional scope is covered; Linux stack high-water and Pi SSH
recovery latency remain explicitly scoped measurement limitations, not inferred
results.

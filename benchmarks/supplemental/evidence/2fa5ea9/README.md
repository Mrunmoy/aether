# Supplemental qualification: 2fa5ea9

PASS against unchanged independently installed runtime
`0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`, harness
`2fa5ea9ac3389aa9163023a3cda503f08e3abe9e`, and actual ThreadX Linux GNU kernel
`4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae`.

Five frozen `4837ebb` eight-hour campaigns were running concurrently. The runner
and measurement tasks used nice 19, compilation used one job, and no affinity or
campaign changes were made. This is a finite contended Linux-host observation,
not a performance ranking, quiet-host baseline, physical MCU result or endurance
completion claim. Native baseline semantics are narrower as documented in the
[fixture description](../../README.md).

The exact command, tools, SDK/source/kernel/binary hashes, CPU/load snapshots and
all subprocess logs are in the archived provenance. Original successful output:
`/tmp/aether-supplemental-2fa5ea9`; runner transcript:
`/tmp/aether-supplemental-2fa5ea9-runner.log`.

All three ThreadX repetitions and twelve fan-out runs passed: 32 warmups and 256
samples per configuration. There are 4608 ThreadX CSV rows (3072 exchange samples
and 1536 clock pairs), 3072 fan-out measured rounds and 1536 fan-out clock pairs.
Every quantile was recomputed from individual raw samples. All observed tracer
IDs were zero. All processes completed cleanly; every Aether block reclaimed
exactly once, reference counts returned to zero, and each separate full-subscriber
probe rejected exactly one lane while delivering to the other N-1 lanes.

## Observations

Ranges below are minima/maxima of the three **per-run medians**, in microseconds;
these are not pooled percentiles or confidence intervals. Instrumentation remains
included. Raw p95/p99/max values are retained in `observations.json` and the archive.

| Measurement | Aether median range | Native median range |
|---|---:|---:|
| ThreadX forward payload-free wait return | 29.696–31.498 | 28.860–30.397 |
| ThreadX reply payload-free wait return | 27.151–27.241 | 26.572–27.665 |
| Publish descriptor to one consumer | 0.391–0.428 | 0.081–0.087 |
| Publish descriptors to four consumers | 0.722–0.807 | 0.087–0.100 |
| One-consumer completion and reclaim | 17.656–18.317 | 16.257–17.588 |
| Four-consumer completion and reclaim | 28.680–36.725 | 26.975–35.763 |

Scheduling tails reached milliseconds in both paths. Fan-out completion includes
consumer validation of every byte of the 4096-byte payload, native wakes/ACKs,
diagnostics and reference retirement. Publication excludes those operations.
Neither numeric closeness nor differences establish superiority: the native
control baseline lacks Aether ownership/lifecycle semantics, and this host was busy.

## Current measured host footprint and accounting

These are x86_64 `sizeof`/region-size observations from the installed SDK, not
portable ABI guarantees or minimum total process memory.

| Object | Bytes |
|---|---:|
| Channel / message slot | 56 / 80 |
| Endpoint registry / entry | 40 / 24 |
| RPC tracker / pending entry | 72 / 104 |
| Publisher / subscription entry | 32 / 104 |
| Ownership ledger / resource / lease entry | 56 / 40 / 56 |
| Shared-channel view / capacity-one region | 24 / 328 |
| Four shared queue regions | 1312 |
| Native descriptor slot logical fields | 44 |
| Full combined mapping object | 6720 |
| Fixture lane / sample observation | 640 / 64 |

The mapping reserves four lanes and both comparison paths even for one consumer;
it includes the shared 4096-byte payload, ACK metadata and alignment. OS mapping
page rounding is separate. Local fixed runtime/fixture storage is itemized in the
fixture README. ThreadX's two channel+slot pairs occupy 272 bytes, the endpoint
registry+two entries 88 bytes, common semaphores+mutex 224 bytes, and two ThreadX
thread objects 720 bytes. Actual host thread stack reservations were 8 MiB each;
the supplied 32 KiB ThreadX stack arrays are not the simulator's host stacks and
no stack high-water observation is claimed. Instrumented ThreadX sample storage
is 1,085,440 bytes; it is not runtime footprint.

Both fan-out paths transport zero payload bytes by copy. Each published descriptor
is 40 bytes; logical shared-lane descriptor write/read volume is 80*N bytes per
block. Aether also serializes its local frame; the native baseline writes directly
to its slot. These are source-derived copy counts, not hardware traffic counters.
Checked reference peak is N+1, final count zero. The measured rounds perform 512*N
successful eventfd writes and 512*N reads across all processes; EINTR retries and
context switches are not inferred from these successful-operation counts.

## Retained artifacts and verification

`raw-evidence.tar.gz` losslessly preserves 78 files: every sample/clock CSV, summary,
verification and build/run log; exact harness and selected kernel archives; both
executed binaries; SDK manifest; provenance; and the initial failed-attempt record.
The SDK archive is identified by hash and remains at the provenance path; it is
not duplicated here. Extracted dependency trees and intermediate build objects
are not duplicated. `RAW_FILE_SHA256.json` covers every archived file. All stored
SDK/archive/binary/result hashes were checked against original files, and every
archive entry was rehashed after archive creation.

To rerun the raw-data verifier without executing a benchmark:

```sh
mkdir /tmp/aether-supplemental-evidence-check
tar -xzf raw-evidence.tar.gz -C /tmp/aether-supplemental-evidence-check
mkdir /tmp/aether-supplemental-evidence-check/success/harness
tar -xf /tmp/aether-supplemental-evidence-check/success/harness.tar \
  -C /tmp/aether-supplemental-evidence-check/success/harness
python3 /tmp/aether-supplemental-evidence-check/success/harness/benchmarks/supplemental/verify.py \
  /tmp/aether-supplemental-evidence-check/success
```

The first harness `03749ee01b71759eb0b33d9cd32c50e2bcb282de` stopped before
configuration or measurement: tarfile's safety filter rejected the unrelated
ThreadX test symlink `test/smp/cmake/run.sh` pointing outside the destination.
Its failure record and original archive hashes are retained under
`failed-03749ee/failure.json`; original archives remain in
`/tmp/aether-supplemental-03749ee`. The corrected harness selects the existing
qualified kernel source closure and keeps the extraction filter enabled. No
runtime/dependency change was needed. This failed setup is not counted as a
measurement run or silently discarded.

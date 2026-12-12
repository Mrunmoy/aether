# Published ecosystem host result

Exact executed fixture: `4d056fe9544149b91f53795093e1ea6206ee5ec2`.

**PASS:** 12 six-process DAQ invocations (four modes, three rotating repetitions)
and six two-process native IPC RPC invocations (two modes, three repetitions).
All 84 process records passed active Release assertions, untraced and with one
application thread each. Only independently extracted published packages were used.
The standalone Aether release and dependency repositories were not changed.

## Published inputs

| Package | Release/source identity | Downloaded archive SHA-256 |
|---|---|---|
| Aether Linux IPC SDK | v0.1.0 / `9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16` | `1c9b9c7b93bb4c2069051161af8e5e41ca99b3210e3762cd3979133c843cf99c` |
| Aeolus Linux SDK | v0.1.0 / `212694b61a9f4e907b4080623481369169eb6dd3` | `59640aa3cfc7a39d92b29f1df664657b83b6258bf258f722ab8c6215f0e9a222` |
| Ouroboros header SDK | v1.0.0 / tag `df296508079fc47de9775cf9f027ac03c9cdbae9` | `8ec8608a196176f7de6bd8b3f710fe0b65d15f5b2d0ac8883ebe3b4deec0db13` |

Aether and Aeolus published checksum lists matched. Ouroboros publishes no checksum
list or package configuration; its actual installed SPSC header matched the release
tag byte-for-byte. Its archive hash identifies the fetched asset, not a publisher
signature. Release metadata and content comparison are retained in `../discovery`.
All three SDK archives, their supplied checksum files, Aether provenance, exact
fixture source snapshot, built executables, link/compiler commands and raw logs
are retained losslessly in a private external archive, excluded from this repository
and its source packages. `PRIVATE_EVIDENCE.json` records archive hashes; the owner
has the private retention location.

## Combined workload

Each DAQ invocation generated 240 real-time-paced 4 KiB blocks at 25 ms deadlines,
using 128 reusable shared payload slots. Each of DSP, network and diagnostic received
all 240 blocks and verified every byte. The capacity-64 storage subscription accepted
203–204 blocks and explicitly rejected 36–37 during its initial 2.5-second stall.
Variation at the deadline boundary is recorded rather than normalized away.
Each invocation reclaimed all 240 resources, retired every delivered lease, and
finished with zero resources, producers, leases and pending reclaims. Rollback on
rejected delivery did not affect the other subscriptions.

Within every six-process graph, acquisition also completed 16 asynchronous control
RPCs with four-byte application payloads. The publisher executed each handler once,
published exactly 16 replies and experienced actual capacity-one response-output-full
(31–37 rejected attempts per invocation), retaining one result until publication.
No handler rerun or staging result queue was used. Native IPC lifecycle tests separately
used 32-byte application payloads, yielding 128 terminal outcomes per client: 112
successful replies, eight cancellations and eight expiries; eight late cancelled
replies were classified. Their output-full retry path executed in all six runs.

## Observed accounting

The following totals cover **three invocations / 18 process records per DAQ mode**.
Native eventfd writes are application attempts, not scheduler context switches or
Aeolus internal wake syscall counts. One-shots track actual acquisition/resume/RPC
and watchdog deadlines; there is no periodic polling fallback. A delayed acquisition
callback can produce the due sample without requiring an additional timer callback.

| Mode | Timer callbacks | Source callbacks | Native wake attempts | Voluntary switches | Involuntary switches | CPU user / system (µs) |
|---|---:|---:|---:|---:|---:|---:|
| Aether | 723 | 5159 | 6252 | 5606 | 325 | 55274 / 147892 |
| Aether + Aeolus | 722 | 5126 | 6214 | 5526 | 317 | 100795 / 142470 |
| Aether + Ouroboros | 723 | 5170 | 6257 | 5651 | 227 | 53224 / 146801 |
| All three | 722 | 5131 | 6242 | 5574 | 272 | 84509 / 152916 |

The host was Linux 6.8.0-149 x86-64/glibc 2.35, GCC 11.4, Release `-O3`, nice 10,
unpinned affinity CPUs 0–11. Initial load average was 17.83 / 11.46 / 6.46. Other
host activity and scheduling are not controlled. These finite counts establish
functional/resource accounting; they do **not** establish overhead superiority,
latency guarantees, isolated throughput or a hardware memory-traffic comparison.

For native IPC RPC, three process pairs per mode recorded:

| Mode | Timer callbacks | Source callbacks | Native wake attempts | Voluntary / involuntary switches | Response-full attempts |
|---|---:|---:|---:|---:|---:|
| standalone | 19 | 555 | 423 | 168 / 10 | 24 |
| aeolus | 19 | 564 | 429 | 169 / 11 | 22 |

All six RPC idle probes lasted at least 25 ms and recorded exactly one deadline
callback, zero source callbacks and one wait. Publication/space/half-close wakes
were batched to at most one per progress activation. Native descriptor census
returned to its initial count in each native IPC process.

## Queue and copy scope

The combined topology is one capacity-four acquisition descriptor queue, four
independent publication queues (4/64/4/4), four capacity-64 release-ack queues,
and capacity-four request/capacity-one response channels. Ouroboros replaces the
upstream acquisition queue; it does not add a second queue between two existing
Aether queues. Aeolus supplies descriptor readiness, coalesced continuations and
one-shot timers with zero deferred-work slots. Each process owns one application
thread. It inherits six eventfds; Aeolus mode adds its epoll/internal wake resources.

The shared fixture mapping is 704,896 bytes in every mode, including the 524,288-byte
payload pool, oversized 16 KiB backing regions and inactive alternative ingress.
The Ouroboros ring itself is 192 bytes. This is a fixed comparison layout, not a
minimum deployment footprint; process-local fixture storage also reserves inactive
ledger/RPC fields in roles that do not use them. Raw RSS is reported per process.

Payloads are generated once into shared slots and validated directly; fan-out adds
no payload copy. Source-derived logical shared movement, summed across both sender
and receiver and all three invocations, is:

| Mode | Publication descriptors | Release acknowledgments | Acquisition descriptors | Control RPC frames |
|---|---:|---:|---:|---:|
| Aether | 221600 | 132960 | 11520 | 4224 |
| Aether + Aeolus | 221520 | 132912 | 11520 | 4224 |
| Aether + Ouroboros | 221520 | 132912 | 11520 | 4224 |
| All three | 221520 | 132912 | 11520 | 4224 |

Units are bytes. Each publication is 40 bytes per shared direction, acknowledgment
24 bytes on this ABI, and acquisition descriptor eight bytes per direction. Native
ack decoding adds 24 local bytes per delivery; Aether acquisition decoding adds
eight per block, whereas Ouroboros pops directly into that object. Per DAQ run,
control RPC local copies add 192 client bytes and four bytes per server response
encoding attempt, including full retries. These exclude field encoding/metadata,
initialization, validation, kernel exchanges and cache/bus traffic. The separate
32-byte RPC test has a different payload and is not a matched-payload DAQ comparison.

## Remaining qualification limits

Acquisition-full and acknowledgment-full counters were zero: those waiting/recheck
branches are not claimed exercised by the primary runs. Delivery-full and RPC
response-full did execute. This is a finite trusted Linux process group using a
shared inherited ABI/mapping, not independent tenant authorization, cross-platform
interprocess C++ atomics, restart recovery, fault injection, new endurance, physical
H743/RTOS qualification, or production DAQ deployment. No probe/UART was accessed.
Storage drains bounded batches after its stall rather than modeling sustained disk
bandwidth. Dependency EINTR timeout retry and wake-write failure paths were not
injected. Ouroboros v1.0.0 exposes no per-item reservation API and no installed CMake
config; its public header was consumed directly without a substitute implementation.

The older `../aeolus` c153-package evidence is not part of this result.
The private development-log archive preserves preliminary compiler diagnostics and exploratory
runs, explicitly excluded from primary totals. One development command ran the old
binary after a failed compilation (`build4.log` / `daq-dev-rpc.log`); that run is not
source-qualified and was superseded before the committed primary fixture. Final
primary builds and all 18 invocations passed without a runtime failure.

## Replay and verification

The exact runner command was:

```sh
nice -n 10 python3 qualification/integration/published/run.py \
  --assets /tmp/aether-published-host/assets \
  --output /tmp/aether-published-host-primary-4d056fe
```

The owner retains the original output privately.
All original output checksums, binary hashes and fixture hashes were rechecked.
Every retained primary bundle member is additionally checked by its internal
`RETAINED_SHA256SUMS`; the bundle was reread and verified after creation. Outer
`SHA256SUMS` covers only this report and compact public manifests/results. Raw SDKs,
binaries, build products and archives are excluded from tracked files.
The runner accepts at most three repetitions and rejects an uncommitted fixture.

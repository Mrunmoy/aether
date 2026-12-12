# Corrected-package finite integration — v0.1.1 maintenance release

## Scope and exact candidates

The final standalone maintenance work adds qualification, package metadata and
release controls. It adds no runtime feature or wire-protocol expansion. Native
finite fixtures used candidate `86b0e23535533de9b132ad39c2c9217e91cab2a8`;
final SDK metadata/consumer checks used `b630ce2d6fa5dd9eba941849067b22fd3bf32a62`.
The latter changes packaging evidence/metadata, embedded tests and documentation,
not the native workload or production implementation. Exact merged release identity
and independent post-publication checks are recorded in the v0.1.1 release notes
and machine-readable downloaded package provenance.

## Corrected published dependencies

| Package | Exact revision | Downloaded source/header package SHA-256 |
|---|---|---|
| Aeolus 0.1.2 | `7adec432c7e9e96f43be9fea9098eeab90052733` | `dadd9e9a909469bb3ab3fd2b80e4d512ea48b5049986d9c39e1991383cead78a` |
| Ouroboros 2.0.1 | `81c6dd10a06597a31e3edcbabf0115f271596c86` | `b68c270d9c83df927203d94c8987d0ea23d922df2f796b4e87ca335f27d6866a` |

Publisher checksum lists, exact tag targets and metadata passed independent checks.
All 139 Aeolus published source files and all 11 Ouroboros public headers match
the requested Git revisions. Linux x86-64 used the actual Aeolus binary SDK
(SHA-256 `7636996c0d64bbe36427e99a955f68e63e772c4338435ea868843cc033ac6c60`).
ARM32/AArch64 and embedded profiles rebuild the exact published Aeolus source for
their ABI; no sibling checkout is consumed or modified.

Current CMake uses `find_package(aeolus 0.1.2 EXACT CONFIG REQUIRED)` and
`find_package(ouroboros 2.0.1 EXACT CONFIG REQUIRED)`, with their exported targets.
The actual Pi 2B import records `aeolus::linux` linking `aeolus::core;atomic`;
that dependency comes from Aeolus's export, not a consumer workaround. Ouroboros's
unaltered package is discovered successfully on both 32- and 64-bit hosts.
Historical fixtures intentionally retain old versions and their workarounds;
they are explicitly marked historical, not the current integration entry point.

## Native finite integration

| Host | Actual architecture | Combined terminal result |
|---|---|---|
| Ubuntu | x86-64, 64-bit | PASS |
| Raspberry Pi 2B | armv7l, 32-bit | PASS |
| Raspberry Pi 3B+ | aarch64, 64-bit | PASS |

Each combined run reconciles 2,500 rounds: **10,000 accepted RPCs = 5,000 replies +
2,500 cancellations + 2,500 expiries**, with 5,000 late responses. It checks 7,500
typed deliveries, 2,500 independent subscriber rejections, 2,500 response-full
retries, exact resource/reservation conservation and zero final ownership. Both
terminal verifiers pass; all-sample histogram totals reconcile. The independent
logical recovery preflight accounts for five additional requests separately.

The combined application executes actual installed libraries with deterministic
single-thread clock/notification hooks. It is a native functional test, not a real
ISR, native timing benchmark, RTOS execution or new physical MCU result. Separate
native-poll and Aeolus-epoll two-process IPC tests pass on each host: 128 accepted
requests per client = 112 responses + eight cancellations + eight expirations,
with exact descriptor restoration. Each host's 24 native Aether tests also pass.

Pi clocks are skewed; no system clock, package installation or system configuration
was changed. Pi 2B uses already available private CMake/CTest with command-local
PATH. The initial missing-CTest attempt is retained alongside the successful run.
Both Pis were relinquished after checking that no qualification process remained;
all SSH commands exited. No STM32 or other board was accessed.

## Embedded profiles

Corrected packages cross-link through standard exported targets on M0, M0+, M4,
M7 and A9. Aeolus is rebuilt for each exact Aether SDK toolchain. The consumer uses
the supported single-context Ouroboros policy for its serialized callback; M0/M0+
do not promise lock-free atomic-concurrent policy support. M0 additionally executes
under QEMU. No other profile's cross-link is represented as physical execution.
The ordinary standalone C99 and C++ installed consumers pass for all five SDKs;
both standalone M0 consumers also execute under QEMU.

## Canonical regression checks

All 15 recorded entries passed: `python3 build.py -t`, canonical debug, release,
clang, sanitizers, consume, noalloc, examples, ipc, native, hosted, byte-stream,
tsan, format, and release-gate unit tests. The first entry includes 30 CTests,
139 generator and 16 stream tests. Release-gate tests cover exact event/revision,
genuine PR/base, duplicate release and authorization rejection paths.

## Installed-package checks

Eight native/tooling/development SDKs and five ARM SDKs were built from exact
commits. Fresh extractions passed **21 standalone consumer groups**, including
C++, C99, generated bindings, Python, native/shared IPC and the five ARM profiles.
Final metadata checks require the same release version across native SDK manifests,
CMake ConfigVersion files and ARM manifests/qualification metadata. Version
0.1.1 is package metadata; the wire protocol remains unchanged. Final published
assets are independently downloaded and checked after automatic publication.

## Runtime equivalence and retained endurance

Against published Aether 0.1.0, 240 runtime/codec/transport/generator-tree files are
byte-identical. The only differences in those trees are 11 CMake package version
lines and one descriptive Python docstring. No implementation or API algorithm
changed. Aeolus 0.1.1-to-0.1.2 changes CMake, documentation and a package consumer;
its runtime source is unchanged. Ouroboros changes CMake export/version metadata,
README and its version constant; queue algorithms are unchanged.

Standalone `5d088f0` and four-board
`078e6f48ec587978a531dc8eee4069dfe1d06cf2` remain ancestors, preserving 23,511,804
and 93,897,929 accepted requests and 29,671.121894 seconds concurrent overlap.
The original campaign and supporting archives reverified all 51 and 907 files.
Those historical physical results retain Aeolus 0.1.1/Ouroboros 2.0.0 identities,
firmware hashes, raw data, failed attempts and original limitations. No additional
eight-hour campaign was run or inferred for corrected dependencies.

## Publication controls and limitations

Protected main requires `ci-success`, strict up-to-date checks, conversation
resolution and a PR. Administrators are enforced; required peer approvals are zero;
force pushes and deletions are disabled. The release environment admits protected
branches only. No administrative bypass is used. Automatic and manual release
paths require a genuine merged PR to main and successful CI for that exact merge
SHA; the owner-accepted SHA is checked again before publication. Duplicate versions
are rejected, and release runs serialize without cancellation.

Every release asset receives a Sigstore-backed GitHub build-provenance attestation.
The publishing job verifies the repository, signer workflow and exact source digest
before creating the release. Final independent downloads repeat signature/checksum
and standalone-consumer verification. Existing releases and tags remain unchanged.

Feature freeze follows successful verified publication. Remaining physical,
privileged-Elysium, timing, DMA-revocation, stack-watermark and transport limitations
remain those explicitly recorded in the historical report. The new deterministic
native tests do not expand that physical coverage. Initial harness/compiler/tool
failures are retained; none was a production runtime change or accepted result.

## Durable evidence

`evidence/finite-verification.tar.gz` and its member inventory retain verified
packages, logs, exact source/archive identities, native and cross-link results,
failed attempts, runtime comparison, protection snapshots and cleanup records.
These are Git-tracked; reproducibility does not depend on temporary directories.
See the current README for executable reproduction commands. Public release notes
carry the final release commit and post-publication verification outcome.

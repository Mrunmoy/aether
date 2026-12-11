# Qualified local candidate delivery

> Publication update (2026-12-11): the owner authorizes v0.1.0 as the
> independently usable Portable IPC Framework from baseline
> `b0edd2b1d78963ae1e33bea492342c05ccad0322`. The ecosystem acceptance gate
> is deferred to the next milestone. Historical 2.0.0 candidate records below
> retain their original revisions and scope. See
> [release scope](https://github.com/Mrunmoy/aether/blob/main/docs/RELEASE_v0.1.0.md).


Aether 2.0.0 has completed independent Linux, freestanding, emulator/RTOS,
installed-package and five continuous eight-hour qualifications within the
scopes below. Runtime freeze is `4837ebb22b55e2f71282a32a65f57d23179eef22`.
Later evidence, documentation and external integration fixtures do not change
that runtime. Final integrated acceptance and publication remain pending.

The final local-main revision, complete proposed-publication Git log,
commit-pinned source archive, verified recovery bundle and SHA-256 manifest
are delivery artifacts generated after the last engineering commit. Internal
recovery and coordination material stays private and is not a publication asset.

## Architecture and contracts

The C++20 core owns no allocator, executor, operating-system resources or threads.
Callers supply bounded storage and serialization. Native transports and byte
streams expose progress/readiness; applications or optional executors drive them.
Shared-buffer descriptors carry checked ownership identities rather than process
pointers. Publication, release, retirement and reclamation have distinct outcomes.

| Deliverable | Authoritative documentation |
| --- | --- |
| Architecture and communication model | [Architecture](../doc/architecture-guide.md), [high-level design](../doc/aether-hld.md), [core API](../core/README.md) |
| Public endpoint/RPC APIs | [Endpoints](../core/ENDPOINTS.md), [asynchronous RPC](../core/RPC.md), [blocking wrapper](../core/BLOCKING.md) |
| Ownership and subscriptions | [Ownership](../core/OWNERSHIP.md), [publish/subscribe](../core/PUBSUB.md) |
| Wire protocol and stream framing | [C99 protocol](../protocol/README.md), [wire contract](../core/WIRE.md), [stream RPC](../core/STREAM_RPC.md) |
| IDL and generated bindings | [IDL specification](../doc/core-idl.md), [generator design](../doc/ipcgen-hld.md), [cookbook](../doc/idl-cookbook.md) |
| Elysium contract | [Elysium integration](ELYSIUM_INTEGRATION.md), [existing platform boundaries](ECOSYSTEM_BOUNDARIES.md) |
| Transport/platform limits | [Capability matrix](CAPABILITIES.md), [native Linux IPC](../transports/linux_ipc/README.md), [byte streams](../transports/byte_stream/README.md) |
| Examples and adoption | [Example matrix](../examples/COVERAGE.md), [adoption](../doc/AdoptionGuide.md), [runtime migration](../doc/MIGRATION_RUNTIME_2.md) |

## Qualification evidence

| Requirement | Executed evidence and scope |
| --- | --- |
| Compiler, sanitizer, allocation and concurrency | [Native record](../qualification/evidence/0e9a80a-native/README.md): 30 GCC/ASan-UBSan CTests, 139 IDL tests, 16 Python tests, allocation checks, 14 TSan tests |
| Fuzz and stateful models | Native record includes 100,000 codec fuzz inputs; [stateful model contract](../core/STATEFUL_TESTS.md) describes the separately executed ownership/RPC/channel model. Stream parser endurance is separate from codec fuzzing. |
| Real interprocess behavior | [Five endurance reports](../qualification/evidence/4837ebb-endurance/README.md), [native IPC measurements](../benchmarks/ipc/evidence/final-4837ebb-summary.md) |
| Bare metal, RTOS and AArch64 | [Embedded record](../qualification/evidence/0e9a80a-embedded/RESULT.md): actual FreeRTOS/Zephyr QEMU and ThreadX Linux simulator execution, generated Cortex-M0 firmware, 16 AArch64 tests |
| Cross-language and extracted native packages | [Eight SDK selections](../tools/package_evidence/0e9a80a-all/README.md), [corrected Python SDK](../tools/package_evidence/e1a86cf-python/README.md), C99/C++ generated consumers and Python/CLI interoperability |
| Freestanding ARM installed consumers | [Five ARM profiles](../tools/package_consumers/arm/evidence/4837ebb-reproducible/RESULT.md): 20 C99/C++ links and four Cortex-M0 emulator executions across two identical package builds |
| Performance and footprint | [Performance report](PERFORMANCE.md), [ThreadX finite samples](../benchmarks/rtos/evidence/frozen-4837ebb/README.md), [one-way/fan-out measurements](../benchmarks/supplemental/evidence/2fa5ea9/README.md) |
| CI and release preparation | [Readiness and owner setup](RELEASE_READINESS.md); workflows prepared locally, not executed on GitHub |
| Actual optional Aeolus package integration | [Six finite comparison runs](../qualification/integration/aeolus/evidence/RESULT.md): real IPC, exact RPC accounting, one thread/process, nearest-deadline timers, batched wakes and idle checks; separate owner provenance/failure-path review remains open |

Exact source revisions are retained rather than relabeled as later executions.
The recorded 156-entry runtime/build inventory is identical from native
qualification `0e9a80a` through frozen `4837ebb`. The later Python licence/CI
dependency correction has its own repeated exact-source package evidence.

## Qualified package inventory

[CANDIDATE_PACKAGES.json](CANDIDATE_PACKAGES.json) records 13 SDK archives with
exact hashes, sizes, build revisions, platform scope and independent-repeat
results: seven native/tooling/development SDKs from `0e9a80a`, the corrected
Python SDK from `e1a86cf`, and five ARM profiles from `4837ebb`. The superseded
Python archive is excluded. Three corresponding qualification source archives
retain their original provenance; the final delivery source archive identifies
the final local-main commit separately.
Inventory `packages/...` and `sources/...` paths are relative to the final local
delivery directory, not this repository.

These are qualified artifacts with their actual build revisions, not silently
restamped binaries. ARM profiles use software floating point. Cortex-M0+/M4/M7/A9
consumers were compiled and linked, not executed on those targets. The hosted
development SDK is explicitly development-only.

## Remaining genuine limitations

- Final acceptance requires all four [installed ecosystem modes](INTEGRATED_ACCEPTANCE.md),
  including actual Aeolus/Ouroboros all-three DAQ and overhead accounting.
  Reference adapters and independent endurance do not satisfy that gate.
- [Aeolus owner review](AEOLUS_OWNER_REVIEW.md) records package-provenance questions
  and static interrupted-wait/wake-error observations; no dependency patch or
  unexecuted failure-path qualification is claimed.
- Native macOS and Windows execution remains unavailable. Cross-compilation,
  compatibility execution and prepared CI do not establish native qualification.
- Physical boards, UART/USB devices, hardware floating point and physical timing
  are unqualified. Emulator/simulator results remain explicitly labeled.
- Shared memory assumes compliant peers and the documented ABI/atomic contract.
  Host capability models do not establish privileged OS or DMA revocation.
- Busy-host finite measurements and concurrent endurance establish no general
  performance superiority or minimum context-switch overhead.

Nothing in this delivery grants permission to push, tag, publish, dispatch
release workflows or modify dependency repositories.

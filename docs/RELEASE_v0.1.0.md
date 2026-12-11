# Aether v0.1.0 — Portable IPC Framework

The owner authorized independent publication on 2026-12-11 from qualified local
candidate `b0edd2b1d78963ae1e33bea492342c05ccad0322`. The runtime feature freeze
is preserved. Publication changes cover version metadata, release controls,
packaging, documentation and genuine CI defects only. Exact release identity is
recorded by the release tag, main-push CI and package manifests.

This is an intentional version reset for the replacement framework, not an
upgrade compatible with legacy v1.1.0/v1.2.0. Both historical tags and their
attribution remain intact. Earlier qualification used the development label
2.0.0; those records are not relabelled as executions of the release commit.

## Included implementation

Caller-owned bounded C++20 communication, asynchronous RPC, subscriptions,
shared-buffer ownership and reclamation; independent C99 wire and lite runtimes;
C++, C99 and Python generated bindings; Linux native/shared-memory IPC, hosted C
interface, bounded byte-stream adapters and Python selector-driven progress.
Examples, contracts and installable CMake packages are included in source/SDKs.
The core requires neither Aeolus nor Ouroboros and creates no receiver threads.

## Completed standalone qualification

All five continuous eight-hour campaigns completed with zero integrity failures:

| Campaign | Actual seconds | Accepted workload |
|---|---:|---|
| Shared communication | 28800.002390 | 350,810,704 messages each direction |
| Asynchronous RPC | 28800.000564 | 349,142,960 requests |
| Lifecycle recovery | 28800.253157 | 28,759 generations; 86,277 balanced leases |
| Incremental streams | 28800.000031 | 7,351,361,450 operations |
| Multiprocess DAQ | 28802.512837244 | 1,152,000 produced/reclaimed blocks |

DAQ used one producer and four consumers, one thread each, 4096-byte blocks at a
configured 25 ms interval. Storage backpressure rejected 213,108 blocks while
other consumers accepted every block. Final resources and leases were zero.
Catch-up was permitted; this is not uniform real-time-spacing evidence.
Interrupted initial stream/DAQ attempts contribute no accepted duration.

See [endurance evidence](../qualification/evidence/4837ebb-endurance/README.md).
Native GCC qualification passed 30 CTests, 139 generator tests and 16 Python
tests, repeated with ASan/UBSan/LSan. Allocation checks passed 12 tests; Clang 20
TSan passed 14 applicable tests. Codec fuzzing completed 100,000 inputs.
These claims retain their exact recorded revisions and limitations; TSan is not
an interprocess race proof and sampled RSS is not a universal leak-free proof.

## Platform scope

Linux native IPC and installed consumers have executed qualification. Five ARM
soft-float SDK profiles (M0, M0+, M4, M7, A9) have independent C99/C++ link checks;
M0 additionally executes under QEMU. AArch64 has QEMU user-mode execution.
FreeRTOS and Zephyr have Cortex-M3 QEMU execution; ThreadX has Linux simulator
execution. These do not establish physical-board timing or hardware readiness.

Publication CI executes Linux (Ubuntu 24.04), native macOS 15 ARM64 and native
Windows Server 2022 x86_64 core and applicable hosted-adapter checks. The complete [preparation matrix](https://github.com/Mrunmoy/aether/actions/runs/48762320469)
passed at `e4045b8e654c045a0bea382354d5752e5a3cc185`, including native hosted
IPC, 16 repeated failure cycles with exact resource restoration, and all 139
generator tests on each host. MSVC compiles the C99 source subset in C11 mode. Final acceptance additionally requires the full matrix on
the exact tagged main-push revision. This is finite native runner qualification,
not native eight-hour endurance or broad hardware certification. Historical
Linux POSIX/Wine results are not substituted for native execution. The hosted-development SDK is a Linux POSIX
development package, not a macOS or Windows binary. Python native qualification
is Linux socketpair/PTY only. Physical UART/USB, DMA, board timing and hardware
FPU qualification remain outstanding. Elysium support is a capability model,
not privileged-OS or DMA-revocation qualification.

## Preliminary ecosystem results and next milestone

Actual installed-package Aeolus integration passed six finite runs (native-poll
baseline and Aeolus, three each) using Aeolus revision
`c15354acaf6fb9f0c4a7e03b4a1d0967bbbfd24d`, archive SHA-256
`9d0d7f4b019219b1241610ef3af65c201d24d653012f407fe99f8334d75e9812`.
The Aether SDK was built at `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`;
fixture revision was `7cd0d42e6d49ec799fabc8cc226cd66cb72ffef6`.

The fixture used public fd watches, one-shot deadlines and batched wakes, one
thread per process, bounded shared lanes and no staging payload queue or
Aeolus deferred-work slots. Idle probes showed one timer callback, zero source
callbacks and one wait cycle. This is finite accounting, not universal
zero-overhead or performance-superiority evidence. Response-output-full did not
occur and remains unqualified.

[Owner-review findings](AEOLUS_OWNER_REVIEW.md) remain open: EINTR retries may
extend an absolute wait deadline; eventfd wake-write errors are not surfaced;
and package revision stamps alone do not establish immutable source/binary
qualification provenance. These are static observations, not reproduced failure
claims, and no dependency repository was modified.

Qualified published Aeolus and Ouroboros integration, combined three-library
multiprocess DAQ, response-output-full retry, expanded overhead accounting and
owner-finding resolution are deferred to the [next milestone](NEXT_MILESTONE.md).
They are not prerequisites for this owner-authorized standalone release and are
not represented as completed.

## Assets and provenance

Native CI corrections include the Darwin getentropy declaration and exact
page-rounded shm backing validation, an MSVC diagnostic exception for intentional
cache-line padding, Windows test-fixture path normalization and native resource
warmup accounting. Core algorithms, public runtime APIs and wire formats retain
the feature freeze. Linux endurance results remain tied to their original
implementation and are not claimed as a new release-revision endurance run.

Release assets contain commit-pinned source, eight independent Linux/tooling or
development SDKs, five ARM SDKs, manifests, ARM qualification summary and SHA-256
checksums. Source includes public APIs, examples and documentation. Private Git
recovery bundles, coordination artifacts and raw working-directory archives are
excluded. Detailed historical evidence remains in the repository.

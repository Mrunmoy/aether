# Portable core engineering status

> Corrected-package maintenance update (2026-12-13): current finite integration
> uses Aeolus 0.1.2 and Ouroboros 2.0.1 through standard CMake exported targets.
> Both ARM32 consumer workarounds are absent from the current fixture; older
> physical reproduction fixtures retain their original versions. Native Pi 2B,
> Pi 3B+ and x86-64 checks pass, as do five embedded cross-links. Runtime source
> remains behavior-equivalent to v0.1.0. See the [maintenance report](../qualification/integration/current/REPORT.md)
> and [v0.1.1 release scope](RELEASE_v0.1.1.md). Successful verified publication
> concludes standalone development and enters feature freeze for Elysium.

> Physical integration update (2026-12-13): the final published-package physical
> campaign passed on H743-A, H743-B, Pi 2B and Pi 3B+, with 29,671.121894 seconds
> of conservative concurrent process overlap and independent workload verification.
> Aether 0.1.0, Aeolus 0.1.1 and Ouroboros 2.0.0 were consumed from verified
> downloaded packages/exact published source. Both original Aeolus owner findings
> are resolved. See [consolidated qualification](../qualification/integration/final_physical/REPORT.md)
> for exact scope, ARM32 packaging accommodations, metric limits and hardware release.
> Historical candidate statements below retain their original dates and scope;
> no new release is authorized or published.

> Publication update (2026-12-11): the owner authorizes v0.1.0 as the
> independently usable Portable IPC Framework from baseline
> `b0edd2b1d78963ae1e33bea492342c05ccad0322`. The ecosystem acceptance gate
> is deferred to the next milestone. Historical 2.0.0 candidate records below
> retain their original revisions and scope. See
> [release scope](https://github.com/Mrunmoy/aether/blob/main/docs/RELEASE_v0.1.0.md).


## Historical baseline and version decision

Development started from `c22a561` with a clean checkout. Published history and
tags remain unchanged. The [release history](https://github.com/Mrunmoy/aether/releases)
lists 1.2.0 as the latest release. The incompatible API, language and protocol
transition therefore targets 2.0.0. The independently qualified local candidate
now has a frozen runtime; final integrated release acceptance remains pending.

The baseline legacy runtime built with mandatory Vortex and Ouroboros dependencies,
C++17 and fixed shared rings. The replacement core is independently selectable
without those dependencies. The legacy implementation is retired from the current
tree while its history and attribution remain preserved.

## Historical candidate acceptance boundaries

Independent qualification and integrated qualification are separate obligations.
Development reference adapters do not establish real ecosystem compatibility.
Final acceptance requires independently installed, completed and qualified public
packages of both Aeolus and Ouroboros, with exact versions and package checksums.
Dependency repositories must not be modified or their uncommitted changes consumed.

Required final configurations:

| Configuration | Required evidence | Historical candidate status |
|---|---|---|
| Aether alone | Caller-driven communication, no ecosystem linkage | Independently qualified; five eight-hour campaigns passed |
| Aether + Aeolus | Event-driven IPC without internal receiver threads | Actual package fixture passed six finite comparison runs; final dependency provenance/failure-path review remains open |
| Aether + Ouroboros | Bounded communication buffers through installed package | Not qualified |
| All three | Independent-process DAQ, async RPC, subscriptions, timers, shared-buffer ownership and backpressure | Not qualified |

Integration measurements must account for queue topology, payload copies, threads,
wakeups and context switches against equivalent standalone configurations. A
functional demonstration alone is insufficient. Missing dependency capabilities
or integration defects are reported to the owner rather than patched locally.
If packages are unavailable after independent qualification, retain the qualified
local candidate and defer integrated acceptance and publication.

Runtime freeze is `4837ebb`; all five continuous eight-hour campaigns passed.
Native macOS/Windows and physical MCU execution remain unavailable. Actual
FreeRTOS/Zephyr kernels have executed in Cortex-M3 QEMU fixtures, and ThreadX
has executed through its Linux simulator; their recorded scope is distinct from
physical-board qualification.

## Initial audit findings

The existing frame writer makes separate header and payload publications and
therefore cannot promise atomic complete-frame visibility. The current reader
checks the complete size before consuming, but this does not make publication
transactional. The redesign must publish an immutable complete descriptor once.

The C99 runtime has global buffers and registrations. Its handshake acknowledgment
differs from the C++ representation. Consolidating wire definitions and vectors
must precede cross-language interoperability claims. The existing serial
handshake does not implement its advertised timeout.

Shared memory requires a platform-specific interprocess atomic contract. A
single-context core test cannot establish that contract or protection against
peers with unrestricted shared-region writes.

## Engineering journal

### 2026-12-10 — inventory

- Verified the Aether origin and preserved the original local repositories.
- Read committed Charon and Hephaestus conventions: C++20, snake_case,
  Allman braces, explicit ownership, and dependency-free embedded components.
- Materialized legacy dependencies from the exact committed submodule revisions
  for baseline comparison, without reading evolving dependency implementations.
- Started `python3 build.py -t` for the existing hosted baseline.
- Visually verified the selected celestial-conduit artwork and installed it as
  `assets/banner.png`, using lossless PNG optimization.

This journal records incremental evidence. It is not a completion report.

### 2026-12-10 — first portable modules

- Added independently buildable C++20 `aether::core`: serialized bounded inline
  channels, endpoint registration/native readiness, and a versioned wire envelope.
- Core storage is caller-owned. Endpoints use injected authorization and native
  notification functions; failed wakeup delivery retains logical readiness.
- Added an independently installed `aether_core` CMake package. Its development
  version is 2.0.0; no release or stable protocol acceptance is implied.
- `python3 build.py -t` built the hosted baseline, but sandbox IPC restrictions
  prevented native socket tests. A subsequent native-permission
  `ctest --test-dir build --output-on-failure` passed 249/249 tests.
- `PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test/ -q`
  passed 303 tests. Running without that existing build-script environment
  setting encountered unrelated pytest-randomly/thinc seed errors.
- `tools/build.sh release`: three core test executables passed with GCC 11.4.
- `AETHER_CLANG_CXX=clang++-20 CXXFLAGS=--gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/11 tools/build.sh clang`
  configured a fresh build and passed all three tests. This host's default
  Clang selects an incomplete GCC12 installation; explicit GCC11 selection
  resolves its missing standard library. An initial Clang warning identified
  a redundant narrow-integer comparison; the decoder now retains the decoded
  length in a wide type through bounds validation.
- `tools/build.sh sanitizers` passed all three tests with ASan/UBSan and default
  leak detection outside the sandbox. LSan cannot qualify under ptrace.
- `tools/build.sh consume` passed: installed archive extraction, relocated
  package discovery and standalone executable run. This package exercises only
  the current core; it is not a final SDK.
- Inline channel sizes on GCC11 x86-64: channel 56 bytes, message slot 80 bytes.
  Endpoint entry 24 bytes, registry 40 bytes. These are ABI measurements, not
  serialized representation sizes or cross-platform footprint guarantees.
- The selected banner was losslessly reduced from 2,996,422 to 2,896,427 bytes.

The hosted FrameIO argument validation is fixed and regression-tested, but its
split publication remains a migration issue. New core tests establish only the
explicit serialized-access contract; no concurrency guarantee is inferred.
- Freestanding MinSizeRel core build (`-ffreestanding -fno-threadsafe-statics`)
  passed; `nm -u` reported no undefined symbols for the three core objects.
- `tools/build.sh arm`, using the existing immutable Nix GCC ARM Embedded
  12.3.rel1 toolchain, compiled M0, M0+, M4, M7 and A9 archives. This is a
  cross-compilation check, not firmware execution or timing qualification.
- Review corrected readiness guidance to acknowledge before draining; the final
  condition check and native wait arming require platform serialization. Added
  a queue/readiness functional test; no native wait implementation is implied.

### 2026-12-10 — bare-metal execution

- `tools/build.sh emulate` passed with ARM Embedded 12.3.rel1 and QEMU 8.2.7
  from the existing immutable Nix store. Executed the public channel and wire
  APIs in a Cortex-M0 microbit firmware image, including exhaustion and stale
  generation checks. This is emulator execution, not physical hardware.
- Image text size: 1,840 bytes; data/BSS zero. Stack usage is not yet measured.
  Firmware SHA-256:
  `deb1519144c7227c4287438df58a60fca4c1691d4d0c8ad40f3c67e75f08e798`.
- Initial freestanding link exposed compiler-required memset/memcpy and ARM
  wide-shift helpers. The example now supplies byte operations and links libgcc;
  no allocation or hosted C++ runtime was added. Core host `nm` evidence alone
  must not be generalized to all architectures.

### 2026-12-10 — asynchronous RPC and ownership

- Added a bounded asynchronous request tracker on the existing channel message
  path. Completion entries remain occupied until explicitly collected. Tests
  cover out-of-order responses, cancellation, timeout, clock regression,
  shutdown, transport failure, duplicate/late responses and identity exhaustion.
  Local cancellation does not promise remote execution cancellation.
- Added generation-aware resource and read-only lease tables. Platform callbacks
  authorize operations and reclaim storage only after producer and all borrower
  references retire. Failed reclamation remains retryable; no endpoint death
  forcibly reclaims memory still accessible to consumers or devices.
- GCC11 Release, Clang20 Release and ASan/UBSan with default leak detection passed
  five test executables through the canonical scripts. This remains serialized
  model qualification, not protected-process or real ecosystem integration.

### 2026-12-10 — bounded stream decoding and fuzz sample

- Added caller-driven stream buffering with explicit per-call byte budget,
  stable ready-frame views, backpressure and suffix resynchronization. Timeouts
  use explicit caller reset; no UART/USB driver execution is claimed.
- Wire-codec libFuzzer sample at `baca9764e6dd9d01fbd67631cc2db11375528a1b`:
  seed 20261210, maximum input 292 bytes, requested 30 seconds, completed
  3,428,206 runs in 31 seconds with ASan/UBSan and default leak checks, no failure.
  Binary SHA-256:
  `bd42bc4bb2d8d46b15218b9ca0c00ff92c00cb02ca29ef25c781231b681649eb`.
  Raw output: [fuzz log](evidence/wire-fuzz-2026-12-10.log). This short sample
  is neither exhaustive proof nor one of the required eight-hour campaigns.

### 2026-12-10 — independent subscription progress

- Added brokerless descriptor publication over one exclusive ordinary channel
  per subscriber. Publication prevalidates its per-subscriber result capacity;
  queue or lease exhaustion rejects that delivery without consuming another
  subscriber's progress. No acquisition payload is copied into these queues.
- Failed rollback release retains its lease for retry. Unsubscribe drains queued
  leases and preserves already collected consumer leases. Reclamation failures
  and retired leases are accounted separately.
- Seven integrated test executables passed GCC11 Release, Clang20 Release and
  ASan/UBSan with default leak detection. The expanded archive cross-compiled
  for M0/M0+/M4/M7/A9; the existing channel/wire firmware smoke still passed.
  This does not mean every new module has executed on an MCU or RTOS.

### 2026-12-10 — process transport and DAQ model

- Added an independently selectable Linux SPSC shared-region transport with
  pointer-free versioned metadata, complete-message release publication and
  acquire consumption. Capacity is a checked power of two, including one.
- `tools/build.sh ipc` passed the core suite plus actual independent-process
  transport qualification: 100,000 sends and receives in each direction through
  different virtual mappings, payload/sequence checks, producer shutdown and
  coordinated fresh-generation reconstruction after child termination.
- This transport is Linux same-ABI qualified only. It does not enforce malicious
  peer isolation or implement native connection/wakeup primitives. Recovery
  requires all accesses quiesced; rebuilding while a view is active is invalid.
- `tools/build.sh examples` passed the DAQ model and seven module tests. Over
  1,000 simulated 25ms ticks, each fast subscriber received 1,000 blocks; storage
  received 815 and explicitly rejected 185 during repeated stalls. All 1,000
  resources and 3,815 leases were retired, with final counts zero. This is a
  deterministic model, not the required multiprocess DAQ or real-time benchmark.
- `tools/build.sh noalloc` passed all seven module tests with replacement C++
  allocation operators and linker interception of direct C allocation calls.
  This catches allocation from linked test/core objects; it is not a claim
  that the hosted C runtime itself performs no internal allocations.

### 2026-12-10 — direct sender integration

- RPC now accepts a narrow non-owning sender interface with generation and
  complete-message publication callbacks. Channel convenience APIs delegate to
  it. Missing callbacks reject safely, and rejected sends preserve request IDs.
- Added a shared-memory sender adapter and direct request/response test without
  a local staging channel. Core pending/completion storage remains bounded.
- The seven core executables passed allocation interception, Clang20 Release
  and ASan/UBSan again after the refactor. Extracted package consumption passed.
  RPC tracker footprint is now 72 bytes on this ABI; each pending entry is 104.

### 2026-12-10 — actual RPC processes and FreeRTOS kernel

- `tools/build.sh ipc` now passed ten executables, including actual cross-process
  asynchronous RPC: 16,000 accepted, 12,000 responded, 2,000 cancelled, 2,000 timed
  out, and 4,000 late responses rejected. Contexts persist across 1,000 batches.
- `tools/build.sh freertos` passed using actual FreeRTOS kernel commit
  `6cd736cfeb90ad31223c3c74eb17be6c454863f8` archived read-only, ARM GCC12.3 and
  QEMU8.2.7. Two statically allocated tasks completed 64 RPC exchanges, 128 native
  notifications, 63 slow-subscriber rejections and 64 resource reclamations.
  Final ownership counts were zero. No allocation entry points were linked.
- After the ownership authorization fix, firmware text/data/BSS were
  13,468/8/15,120 bytes, SHA-256
  `e1fd1c243ed68da84bf40fe47de9fc6944e9f23fc07006bd6ae2328f7a3c16c5`.
  This is actual RTOS kernel execution in an emulator, not physical hardware,
  application-ISR, arbitrary task-termination or eight-hour qualification.
- Authorization callback errors now normalize to permission_denied. This prevents
  a callback's reclaim_failed value from being mistaken for an already retired
  lease. Regression tests verify that denied releases retain ownership.

### 2026-12-10 — ThreadX and measured inline costs

- `THREADX_REPO=/path/to/threadx tools/build.sh threadx` passed actual ThreadX
  Linux GNU simulator execution at kernel commit
  `4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae`: one timer completion, 128 native
  notifications, 64 RPC responses, 63 subscriber rejections and 64 reclaimed
  resources, with zero final ownership counts.
- Quiescent task deletion is qualified. Immediate cancellation of an active
  C++ task caused the simulator's pthread cancellation to unwind through noexcept
  frames. That mode remains unqualified; the dependency was not modified and the
  limitation is retained in the integration documentation.
- Added a revision-pinned inline benchmark sample with raw CSV, binary hash,
  compiler/host metadata and ABI sizes. [Performance report](PERFORMANCE.md)
  labels batch-average statistics and the remaining measurement coverage.
### 2026-12-10 — portable protocol, typed contracts and SDK components

- Committed exclusive producer transfer (`fb3fad2`), shared C99 protocol and
  caller-driven C++/C99 RPC interoperability (`3c7d218`), and checked fixed-size
  typed asynchronous IDL contracts (`8daa5ae`). The latter is an additive backend;
  bounded variable fields and typed notifications remain ongoing work.
- Rebuilt `/tmp/aether-lite-integrated` and ran its complete CTest suite: 14/14
  passed, including ownership, stream RPC, C99 service interoperability, and
  real-process shared-memory RPC. This is development qualification, not endurance.
- Built and installed the standalone shared-memory SDK, archived and extracted
  it, then compiled and executed `transports/shared_memory/tests/consumer` with
  only the extracted prefix. Repeated with `WITH_SENDER=ON` and independently
  installed core/wire packages; both passed with GCC 11.4.
- Release publication remains deferred until real installed Aeolus/Ouroboros
  integration and all independent final qualification complete. Reference
  adapters cannot satisfy that gate; no dependency implementation was modified.

### 2026-12-10 — dependency readiness boundary

- Read only committed Aeolus metadata at `826dd875c3b1ccf8665446ee470c5fbd890405a9`
  and Ouroboros metadata at `4fed4da8cacadd37b8ab2eb37b88fe761ca4a2dd`.
  Aeolus exposes a candidate public executor/package interface, but its committed
  journal does not establish completed final qualification. The checked Ouroboros
  main checkout remains the legacy revision. No uncommitted implementation was read.
- No qualified independently installed package pair has been established for
  final acceptance. Development continues independently. A future adapter build
  against candidate commits would remain development evidence until the owners
  supply completed qualified APIs/packages. No dependency repository was modified.

### 2026-12-10 — threaded publication race qualification

- Added a concurrent SPSC producer/consumer test at capacities 1 and 16, checking
  all 64 payload bytes and sequence identity for 200,000 messages, then concurrent
  close/drain. The standalone test passed under Clang20 TSan.
- `tools/build.sh tsan` now selects Clang and includes the Linux shared-memory
  tests. All 13 tests passed. TSan only instruments within a process; passing
  forked tests does not establish cross-process race detection. Binary/source
  hashes are in `docs/evidence/shared-thread-tsan-2026-12-10.txt`.

### 2026-12-10 — direct transport subscription delivery

- Added a non-owning publication queue interface while retaining the channel
  overload. Shared-memory subscriptions now publish descriptors straight into
  their transport queue; no staging message channel is constructed. The public
  decoder checks syntax only; mapping/lease authentication stays platform-owned.
- An actual child process read one shared 4096-byte buffer through 32 deliveries
  and returned 12-byte lease acknowledgements. A capacity-one slow subscriber
  accepted one delivery and rejected 31 while the fast consumer continued. All
  33 leases retired and the resource was reclaimed exactly once. Cleanup took
  over the fast consumer role only after waitpid confirmed child exit.
- Integrated CTest passed 17/17; ASan/UBSan passed 15/15 with the portable C99
  runtime excluded from that separate configuration. Updated subscription entry
  footprint is 104 bytes on x86_64; publisher remains 32 bytes. This is finite
  development evidence, not the required multi-process DAQ endurance campaign.

### 2026-12-10 — AArch64 user-mode execution

- Located the existing Nix AArch64 GCC13.3 toolchain and QEMU8.2.7 without
  changing any ecosystem project. Added an explicit Linux cross toolchain and
  executable `tools/build.sh arm64` operation; missing compiler/emulator/runtime
  fails configuration. Core/C99/interop/DAQ tests passed 13/13 under QEMU.
- This is actual AArch64 executable emulation, not physical execution or native
  performance evidence. Binary hashes and limits are recorded in
  `docs/evidence/aarch64-2026-12-10.txt`.

### 2026-12-10 — native IPC and real-time DAQ process workload

- Integrated caller-driven Linux IPC passed 16/16 via `tools/build.sh native`,
  including 2000 asynchronous RPCs with eight requests per native wake batch,
  process termination/reconnect, exact descriptor cleanup and one thread per
  participant. An initial approval-review timeout was retried once successfully;
  actual Unix socket execution required leaving the socket-restricting sandbox.
- `tools/build.sh daq 8 648f82e` built an exact committed archive, installed and
  extracted its SDK, and executed five independent processes for at least eight
  seconds. It produced/reclaimed 320 blocks at configured 160 KiB/s. The three
  fast consumers accepted every block; storage stalled twice with explicit
  rejection. All 128 RPCs reached accounted terminal states. Every process had
  one thread. Raw results, binary/source/SDK hashes are retained in
  `docs/evidence/daq-process-648f82e.txt`. This is not eight-hour endurance.

### 2026-12-10 — default independent build and standard helper

- Root CMake now defaults to the independent C++20/C99 runtime without ecosystem
  submodules. A fresh default configure/build/CTest passed 11/11. The migration
  baseline remains explicitly selectable while hosted transport migration finishes.
- Replaced the legacy fat-archive build helper with portable/native build/test
  operations and exact-commit SDK packaging. `python3 build.py -t --build-dir
  /tmp/aether-helper-qualification` passed native/core/C99 tests and all 358
  generator tests. Dedicated build cleanup checks for a CMake cache before
  deleting nonempty output; it no longer removes all qualification directories.
- README now describes current APIs and evidence instead of unsupported latency
  comparisons with unrelated systems or obsolete default build instructions.


### 2026-12-10 — transport and migration qualification

- Added bounded byte-stream progress and bidirectional notifications; actual PTY
  exchanges use the C99 service. The Linux serial-device adapter adds explicit
  raw termios setup and no application buffer/thread. Integrated tests and untraced
  ASan/UBSan/LSan passed without accessing physical hardware.
- Added opt-in hosted platform implementations. MinGW/Wine and Linux POSIX
  compatibility evidence passed; native macOS/Windows execution is still pending.
- Added caller-owned multi-client Linux services with independent backpressure,
  retained prepared responses, partial broadcasts and bounded stop/drain. Native
  integrated suite passed 20/20 at c75a0c3's implementation boundary.
- Generated float32/float64 and bounded UTF-8 codecs passed 361 generator tests,
  GCC/Clang cross-language fixtures and actual Cortex-M0 QEMU firmware. Observed
  overwritten stack was 1,312/8,192 bytes, not a worst-case or ISR stack bound.
- Typed five-process DAQ at 999d405 passed an eight-second exact-commit extracted
  SDK/tooling run. All 320 blocks were reclaimed; each process had one thread.
  This remains short qualification, not an eight-hour campaign.
- Stateful reference models across four seeds passed 800,000 total channel/RPC/ownership
  transitions with allocation interception and ASan/UBSan/LSan. No 64-bit
  generation exhaustion or exhaustive state-space proof is implied.
- Host IPC and actual ThreadX simulator comparisons retain individual raw samples,
  resource/copy accounting and exact source/package identities. Busy-host tail
  variation prevents general performance ranking or MCU timing inference.
- Six default Linux SDK components plus an opt-in hosted-development component
  now have packaging paths. Separate recorded repeated builds demonstrated
  byte-identical archives at 0cb53c8 (five earlier SDKs) and 41b66c7 (byte/hosted).
  The final frozen package inventory must be rebuilt and qualified again.
- Private recovery bundle/source checkpoints were verified by restoring and
  running Git fsck. These are local recovery artifacts, not release assets.

Native C/Python adoption surfaces, remaining example migration and legacy removal
are still in progress. Feature freeze and all five continuous eight-hour runs
remain outstanding. Aeolus's latest checked committed journal records endurance
work launching; Ouroboros's checked committed tree remains its legacy baseline.
Final integration requires completed qualified installed packages, without edits
to either dependency repository. No push, tag, publication or repository settings
change has occurred.


### 2026-12-10 — obsolete runtime retirement

Replacement native C99 callers, Python stream clients, typed service composition,
serial support and installed examples passed before retiring the old runtime.
Removed old C++ classes/C API, global C99 dispatcher, application-specific legacy
examples/tests/benchmarks and mandatory dependency gitlinks. Published Git history,
licenses and independent module attribution remain intact; external ecosystem
repositories were not modified. Local dependency folders removed here were plain
read-only-archive copies created during baseline audit, not owner checkouts.

The rebuilt standard helper passed 28 CTests, 139 current generator tests and 16
Python stream tests. These counts are not comparable coverage percentages against
the retired suites. The IDL migration guide records exact removed/retained test
inventory. Prepared benchmark CI now uploads finite evidence only; the old
automatic dashboard publication workflow was retired without invoking any workflow.
Nix shell syntax parsed using an isolated temporary store, without downloads or
system-store modification; no new Nix development shell execution is claimed.

Independent review identified a Linux service dispatch fairness issue under a
one-request budget with multiple continuously ready clients. A bounded rotating
start and focused regression are being implemented before feature freeze. The
five endurance campaigns have not begun, and integration/publication remain pending.


### 2026-12-10 — frozen candidate and endurance launch

Frozen implementation: `4837ebb22b55e2f71282a32a65f57d23179eef22`.
The service fairness correction, shared C ABI, migrated examples, legacy
retirement and formatting are complete. Final native qualification at `0e9a80a`
passed 30 CTests, 139 generator tests and 16 Python stream tests, including the
full sanitizer configuration. Allocation checks, TSan, 100,000 codec fuzz inputs,
actual RTOS execution, generated Cortex-M0 firmware and 16 AArch64 tests passed.
The retained runtime/build blob inventory establishes equivalence through the
frozen revision. See `qualification/evidence/0e9a80a-native` and
`qualification/evidence/0e9a80a-embedded` for exact commands, hashes and limits.

All eight native/language SDK selections reproduced byte-for-byte in two exact
`0e9a80a` builds. ARM archive timestamp nondeterminism was diagnosed and fixed
with explicit deterministic archiver flags; all five profiles reproduced at the
frozen revision, with 20 extracted consumer links and four M0 executions passing.
Final IPC evidence contains 120,000 measured samples across 12 runs; final
ThreadX evidence contains 2,512 verified samples. Neither establishes general
performance superiority or physical MCU timing.

Five independent 28,800-second runners launched at 03:45:03 UTC on 2026-12-10
against the frozen revision, under `/tmp/aether-endurance-4837ebb`. Shared, RPC,
and lifecycle use `qualification/processes/run.sh --mode MODE --seconds 28800
--seed 20261210 --revision FULL_SHA --output NEW_DIRECTORY`; stream uses the
equivalent stream runner at nice 10; DAQ uses `AETHER_DAQ_OUTPUT=NEW_DIRECTORY
qualification/daq/run.sh 28800 FULL_SHA`. Startup tests passed and native process
inspection confirmed reduced scheduling priority. Build/startup time does not
count toward each binary's required duration. These campaigns are running, not
accepted; final terminal evidence must establish duration and accounting.

See `qualification/FREEZE.md` for freeze and acceptance rules. Native macOS and
Windows execution remains unavailable. Final Aeolus/Ouroboros integration is
deferred until their qualified installed packages are available; reference
adapters do not count. No dependency repository, publication setting, tag or
remote branch was modified.


### 2026-12-10 — delivery audit and interrupted runners

The requirement audit added an explicit example execution matrix and a map of
existing native reference integration boundaries. It found a missing Python SDK
licence and an unstated pytest dependency in the prepared release packaging job.
Both were corrected at `e1a86cf`; two exact-source Python-only package runs passed
and reproduced their outputs, including byte-identical installed/source licences.
The old Python archive is superseded. All 156 recorded runtime/build blobs remain
unchanged; ongoing campaign binaries are not rebuilt for packaging-only changes.

At 03:55:56 UTC, the stream and DAQ runner tool handles reported exit 143; their
processes were absent and neither had a terminal result. The cause of signal
termination is not established. Raw interrupted evidence remains untouched.
These attempts do not qualify any part of the required continuous duration.
Fresh full-duration runs use transient user services
`aether-qualification-stream-4837ebb` and `aether-qualification-daq-4837ebb`, with
new `retry-stream`/`retry-daq` directories under the original evidence root.
The other three original campaign processes remained live and were not restarted.
All five still require complete terminal duration/accounting evidence.


### 2026-12-10 — supplemental measurement closure

The audit's one-way notification, shared-buffer fan-out and current footprint
measurement gaps now have exact-harness evidence at `2fa5ea9`, using the unchanged
installed `0e9a80a` runtime. Three ThreadX repetitions and twelve one/four-consumer
fan-out runs passed raw timestamp, reference, full-lane rejection, child cleanup
and tracer-status checks. The first `03749ee` setup attempt safely rejected an
unrelated ThreadX test-tree symlink before building; its failure remains recorded.
The corrected runner archives the already-qualified simulator source closure and
retains safe extraction. Five concurrent endurance campaigns and nice 19 execution
are disclosed; these finite observations establish no performance ranking.

### 2026-12-10 — five continuous endurance campaigns completed

Shared, RPC and lifecycle completed at 11:45:14–15 UTC; the full replacement
stream and DAQ runs completed at 11:56:52 and 11:57:01 UTC. Each measured at least
28,800 continuous seconds at frozen `4837ebb`, exited zero and reported zero
integrity failures. Independent checks verified exact source/binary hashes,
preflight results, RPC outcomes, ownership/lease balances, stream accounting,
DAQ scheduled volume and process cleanup. All known persistent campaign PIDs
are absent; lifecycle wait4 accounting covers its replaced children.

The five reports, terminal data, lossless raw archive, 2,799-entry qualification-file inventory,
verification script and successful fresh-extraction replay are retained under
`qualification/evidence/4837ebb-endurance`. Initial RSS increases are explicitly
reported; aggregate ranges and checkpoint/peak observations do not prove zero
allocation or exclude every leak. Interrupted attempts remain preserved and
contribute no accepted duration. Final installed ecosystem integration remains
pending, and no publication or dependency repository modification occurred.

### 2026-12-10 — actual installed Aeolus integration and local delivery audit

The actual Aether Linux SDK and Aeolus 0.1.0 Linux package were independently
extracted and consumed by fixture `7cd0d42`. All six alternating native-poll/Aeolus
runs passed (12 process records): each client collected 128 requests as 112
responses, eight cancellations and eight expirations, with eight late cancelled
replies. Each process remained single-threaded and restored its descriptor census.
The final fixture uses nearest-deadline one-shot timers, zero deferred-work slots,
coalesced continuations and at most one peer wake per progress activation. Every
25 ms idle probe observed one deadline callback, zero source callbacks and one
wait. Preliminary periodic-timer evidence remains explicitly superseded.

`qualification/integration/aeolus/evidence/RESULT.md` retains the exact package,
source and binary identities, raw output, source-derived copies and per-process
context switches. The small scheduling-dependent samples establish accounting,
not performance superiority. Response-output-full retry and dependency EINTR/wake
error paths were not exercised; owner review is recorded in
`docs/AEOLUS_OWNER_REVIEW.md`. No dependency source was changed.

The delivery audit maps the required artifacts in `docs/LOCAL_CANDIDATE.md` and
records 13 repeated, qualified SDK archive identities in
`docs/CANDIDATE_PACKAGES.json`. Internal recovery/tool-session metadata is preserved
privately and excluded from the public endurance archive; that archive's 2,799
qualification entries were freshly extracted and verified with identical terminal
results. Original baseline ancestry and both original tag refs remain unchanged.
Ouroboros/all-three acceptance and unavailable native-platform/physical execution
remain explicitly deferred. Final local main and recovery artifacts are finalized
separately after these engineering commits; nothing is published.

## Owner-authorized v0.1.0 publication preparation (2026-12-11)

The owner selected baseline b0edd2b1d78963ae1e33bea492342c05ccad0322 and
deferred the ecosystem gate to the next milestone. Legacy tags remain pinned.
The full hosted/ARM matrix passed at e4045b8e654c045a0bea382354d5752e5a3cc185
(run 48762320469). Genuine CI defects corrected: reset-version installed CMake
dependencies; retired macOS runner; Darwin declaration and shm page rounding;
MSVC intentional-padding diagnostic; Windows fixture path escaping. Windows
resource diagnostics identified a native WaitCompletionPacket on first failure
cycle; all 16 subsequent cycles require exact resource restoration.

Local preparation also qualified 13 SDKs and 21 extracted consumer groups,
including both M0 QEMU consumers. Source exports omit raw working archives and
private metadata. Final publication still requires exact merged-main push CI,
owner SHA authorization, release packaging and verification of downloaded assets.
No dependency repository changes were made. See RELEASE_v0.1.0.md and
NEXT_MILESTONE.md for the accepted scope and retained integration work.

## 2026-12-13 — final physical integration and retained evidence

Preserved standalone H743 qualification `5d088f0` and its 23,511,804-request
endurance. Frozen integration revision `078e6f4` ran four concurrent physical lanes:
H743-A 6,089,090 replies and 12,178,180 actual DMA transfers; H743-B 39,177,332 mixed
RPC outcomes; Pi 2B 19,367,580 and Pi 3B+ 29,263,927 accepted requests. All terminal
accounting, duration, bounded ownership, scoped allocation and latency checks pass.
A performed eight native USB controller disconnect/re-enumeration recoveries.
B's all-three-library finite cache-on matrix passed bare metal, FreeRTOS, ThreadX
and Zephyr; its endurance lane is bare metal. The Pis also passed native IPC and
finite Ubuntu-mediated Pi/Pi and Pi/H743 paths. No direct MCU-to-MCU topology or
native Aether network-stack capability is inferred.

Both published Aeolus 0.1.1 owner-review paths passed independent checks. The ARM32
Ouroboros package-version architecture restriction and Aeolus libatomic export
accommodation remain documented; no dependency repository was changed. Original
runtime regressions, all 63 installed-package command groups, verifier tests and
post-campaign canonical formatting/targeted finite checks passed within their
reported scope. Raw unsuccessful attempts and the optional ThreadX header probe
failure remain available alongside accepted evidence.

Lossless local archives retain raw UART/latency/checkpoint data, executed firmware,
build/source identities and independent verification. Fresh extraction and all
four workload replays pass. Post-campaign style-only changes preserve the executed
source/binary identities; new finite Pi builds are separately identified. Exact
commands, counts, limitations and release checks are linked from the consolidated
report. No runtime features, mandatory dependencies, push, tag or release added.

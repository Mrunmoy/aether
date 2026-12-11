# Local candidate freeze

> Publication update (2026-12-11): the owner authorizes v0.1.0 as the
> independently usable Portable IPC Framework from baseline
> `b0edd2b1d78963ae1e33bea492342c05ccad0322`. The ecosystem acceptance gate
> is deferred to the next milestone. Historical 2.0.0 candidate records below
> retain their original revisions and scope. See
> [release scope](https://github.com/Mrunmoy/aether/blob/main/docs/RELEASE_v0.1.0.md).


The frozen implementation revision is
`4837ebb22b55e2f71282a32a65f57d23179eef22` (Aether 2.0.0 local candidate).
Later evidence and documentation commits do not change this implementation.
Any runtime, protocol, or compilation-input change requires renewed qualification
and a new freeze before release acceptance. Packaging-only corrections require
separate exact-source package qualification and recorded runtime equivalence.

Native correctness, sanitizers, allocation checks, fuzzing, actual RTOS tests,
AArch64 execution, and independently extracted native SDK consumers were
qualified at `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`. The 156 runtime/build
blob entries recorded in `evidence/0e9a80a-native/runtime-blob-inventory.txt`
are identical through the frozen revision. The intervening packaging change
sets deterministic GNU ARM archive metadata and records archiver versions.
All five corrected ARM SDK profiles were independently rebuilt twice at the
frozen revision; all archives matched, 20 consumer links passed, and four
Cortex-M0 emulator executions passed. See the retained native, embedded, and
package reproducibility evidence for exact scope and toolchains.

Five continuous 28,800-second campaigns are required after this freeze:
shared communication, asynchronous RPC, lifecycle recovery, incremental stream
parsing, and the multi-process DAQ workload. Short preflights are not endurance
acceptance. Each campaign must retain its exact source revision, raw output,
elapsed duration, exit status, and integrity/ownership accounting. Concurrent
campaigns are correctness endurance evidence, not isolated performance data.

All five required campaigns have now completed successfully. The
[retained terminal evidence](evidence/4837ebb-endurance/README.md) records exact
duration, complete accounting, provenance, cleanup and archive replay. The two
interrupted attempts remain separately retained and contribute no accepted time.

Linux native execution, RTOS simulators/emulators, and ARM cross-compilation
are distinct qualification scopes. Native macOS and Windows execution and
physical-device timing remain unqualified; compatibility execution and prepared
CI do not establish those claims.

Final integrated acceptance remains deferred until completed, qualified public
Aeolus and Ouroboros packages are independently installed and consumed. It must
demonstrate Aether alone, Aeolus-driven IPC without internal receiver threads,
Ouroboros bounded buffers, and all three in a realistic multi-process DAQ with
asynchronous RPC, subscriptions, timers, shared-buffer ownership, and
backpressure. Queue, copy, thread, and context-switch accounting must accompany
that evidence. Reference adapters do not satisfy this gate. Dependency
repositories must not be modified; defects or missing capabilities are to be
reported to their owner.

This freeze authorizes neither publication nor a release claim. The candidate
and its local recovery artifacts are retained while outstanding acceptance
gates remain open.

## Packaging correction after runtime freeze

Revision `e1a86cf4d0aaff8bfa9a80cfff84bb14b4ba7773` adds the missing project licence
to the Python SDK and explicitly installs pytest in the prepared release job.
It changes neither compiled runtime inputs nor campaign sources. The recorded
156-entry runtime/build inventory remains identical to the frozen revision.
Two exact-source Python package runs passed extracted tests and licence byte
comparison and reproduced every output. See
[corrected Python SDK evidence](../tools/package_evidence/e1a86cf-python/README.md).
The older `0e9a80a` Python SDK is superseded for delivery; the other independently
qualified SDKs retain their actual provenance. This packaging correction does
not relabel or restart the unchanged-runtime endurance evidence.

## Publication compilation corrections

The v0.1.0 publication preserves runtime behavior. Metadata changes select 0.1.0
CMake package versions and the corresponding installed dependencies/SONAME. Native
CI exposed a missing Darwin-only `<sys/random.h>` declaration include and MSVC
C4324 on deliberately cache-line-aligned shared atomics. The include is guarded
by `__APPLE__`; the MSVC build suppresses only the intentional padding diagnostic.
Neither changes protocol, storage layout, algorithms, queues or threading.
The complete hosted matrix requalifies these compilation inputs. Historical
eight-hour evidence remains tied to its original unchanged Linux implementation;
no new endurance execution is implied by publication.

Native CI additionally exposed Darwin page-rounded POSIX shared-memory backing.
Darwin now validates that exact rounded backing size while retaining the original
logical lane layout. Linux's expected size and runtime semantics are unchanged.
Windows diagnostics identified an OS WaitCompletionPacket retained on first
failure-path use. The fixture warms that path once, then requires exact handle
restoration after each of 16 complete failure cycles. No per-cycle tolerance is
permitted. These fixes add no feature, queue, copy or runtime thread.

# Integrated release acceptance

> Publication update (2026-12-11): the owner authorizes v0.1.0 as the
> independently usable Portable IPC Framework from baseline
> `b0edd2b1d78963ae1e33bea492342c05ccad0322`. The ecosystem acceptance gate
> is deferred to the next milestone. Historical 2.0.0 candidate records below
> retain their original revisions and scope. See
> [release scope](https://github.com/Mrunmoy/aether/blob/main/docs/RELEASE_v0.1.0.md).


Aether can be developed and qualified independently. Final integrated acceptance
requires the completed, qualified public APIs of Aeolus and Ouroboros, consumed
as independently installed packages. Candidate-commit experiments and reference
adapters are development evidence only. No dependency source is patched by
Aether's integration work.

## Required execution modes

| Mode | Required demonstration |
|---|---|
| Aether alone | Installed core, transport and C99 components operate without an Aeolus/Ouroboros build dependency; direct caller-driven progress works |
| Aether with Aeolus | Native readiness drives IPC and asynchronous completions through the actual installed executor API; no Aether receiver thread is created |
| Aether with Ouroboros | Actual installed bounded buffers carry communication with explicit capacity, complete-message publication and rejection; adapter adds no staging queue |
| All three | Independent producer, DSP, storage, networking and diagnostics processes execute the realistic DAQ workload with asynchronous RPC, subscriptions, timers, shared-buffer leases and repeated storage stalls |

The DAQ acceptance workload runs at 160 KiB/s, with repeated 2.5-second storage
stalls. Every subscriber has independent delivery/rejection accounting. A stalled
subscriber cannot stop other consumers or release their ownership. RPC completion,
timeout, cancellation and late-response counts must balance. Each buffer and
lease must end in a recorded live or terminal state; final quiescent recovery
must leave no outstanding ownership. Peer termination and reconnection must not
accept stale generations or reclaim memory still accessible to a live consumer
or device.

## Evidence captured for every mode

- Aether and dependency exact commits, versions, qualification references,
  installed package hashes, compiler/ABI, configuration and executable hashes.
- A consumer built from an extracted SDK using public package targets. Build
  inputs must not resolve to dependency source-tree or uncommitted headers.
- Process/thread inventories before, during and after execution, including
  executor-owned threads separately from any library-created threads.
- Queue inventory with purpose, capacity, owner and memory footprint; identify
  the actual transport queue and any executor work queue. Readiness should use
  coalescing/native readiness rather than enqueueing duplicate payload work.
- Copies of acquisition data, descriptor copies and serialization operations
  counted separately. Shared-buffer fan-out must not copy acquisition data into
  each subscriber queue. Any unavoidable cross-address-space or byte-stream
  copies must have a stated purpose.
- Wakeups and context switches measured under comparable payload, capacity,
  load and scheduling conditions. Compare the same Aether workload with direct
  progress and with the optional integrations; explain each added mechanism.
- Delivery, rejection, pending RPC, timer, ownership, shutdown/recovery and
  integrity totals, along with raw measurements and terminal results.

Structural review and instrumentation are both required to establish that an
adapter introduces no unnecessary queues, copies, threads or context switches.
A claim of zero overhead cannot be inferred from successful functional tests.
Emulator timing is never substituted for physical or native timing.

## Dependency readiness and defect handling

Independent engineering and qualification proceed without waiting for either
library. When qualified packages become available, preserve their package and
qualification identities before integration. Missing capabilities or integration
defects are reported to the owner with the public API involved, observed behavior,
required contract and Aether-side evidence. Aether may correct its own adapter;
it must not patch a dependency repository or silently replace its behavior.

If dependencies are not ready after independent qualification, retain a qualified
local candidate and its evidence. Defer final integrated acceptance and
publication. Reference adapters do not close the gap. The release workflow's
`AETHER_INTEGRATED_ACCEPTANCE_SHA` must name the exact Aether revision whose
complete evidence the owner has accepted; it remains separate from publication
authorization. No acceptance value or publication permission is set by this work.

Current status: independent qualification includes all five completed continuous
eight-hour campaigns. [Actual Aeolus installed-package integration](../qualification/integration/aeolus/evidence/RESULT.md)
passed six finite standalone/Aeolus comparison runs with exact accounting,
single-threaded processes, nearest-deadline timers and bounded notification work.
Dependency provenance/failure-path questions remain in the
[owner review](AEOLUS_OWNER_REVIEW.md). Ouroboros and all-three acceptance remain pending. No final
integrated acceptance has been recorded. Independent evidence does not replace
the installed ecosystem configurations and overhead accounting required above.

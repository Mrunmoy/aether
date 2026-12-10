# Installed Aeolus integration: retained result

Exact fixture: `7cd0d42e6d49ec799fabc8cc226cd66cb72ffef6`.
Aether installed SDK: `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`.
Aeolus package BUILD_COMMIT stamp: `c15354acaf6fb9f0c4a7e03b4a1d0967bbbfd24d`.

The exact package SHA-256 values in `manifest.json`, not the mutable stamp alone,
identify the consumed binaries. Both input archive hashes were rechecked after
execution. No source-tree dependency fallback was used.

All six alternating standalone/Aeolus runs passed. Each client accepted and
collected 128 requests: 112 successful responses, eight local cancellations and
eight deadline expiries. Eight eventual cancelled replies were identified. Servers
decoded 128 requests, published 120 replies and intentionally omitted eight.
Each process checked one application thread repeatedly, exact frame bytes, bounded
dispatch and complete native descriptor census recovery.

One-shot nearest-deadline timers replace the preliminary periodic implementation.
Every client idle probe lasted at least 25 ms and recorded exactly one deadline
callback, zero source callbacks and one wait cycle. No 1 ms polling/heartbeat was
used in these runs. Native data/space/half-close notifications are batched to at
most one write per progress activation. No deferred Aeolus work was queued.

| Mode | Repeat | Role | Timer callbacks | Native wake attempts | Full request rejects | Voluntary / involuntary switches |
|---|---:|---|---:|---:|---:|---:|
| standalone | 1 | client | 2 | 76 | 12 | 15 / 0 |
| standalone | 1 | server | 1 | 72 | 0 | 19 / 0 |
| aeolus | 1 | client | 3 | 73 | 2 | 7 / 0 |
| aeolus | 1 | server | 1 | 71 | 0 | 24 / 0 |
| aeolus | 2 | client | 3 | 75 | 2 | 22 / 1 |
| aeolus | 2 | server | 1 | 72 | 0 | 24 / 0 |
| standalone | 2 | client | 2 | 74 | 4 | 26 / 0 |
| standalone | 2 | server | 1 | 71 | 0 | 27 / 0 |
| standalone | 3 | client | 3 | 74 | 9 | 30 / 0 |
| standalone | 3 | server | 1 | 71 | 0 | 21 / 0 |
| aeolus | 3 | client | 3 | 73 | 6 | 22 / 1 |
| aeolus | 3 | server | 1 | 71 | 0 | 29 / 0 |

Counts depend on scheduling/coalescing; these are finite accounting observations,
not a statistically isolated performance comparison. Baseline mode uses native
poll with the same nearest real deadline, application logic and capacities, while
linking the same executable/clock helper; it does not initialize an Aeolus reactor.

Shared frame copies total 24,768 logical bytes per process pair for accepted traffic.
Successful-path RPC local payload copies total 15,104 bytes; per-process result
rows additionally include 32 bytes for each rejected frame-encoding attempt. This
is source-derived work, not hardware bus measurement. It excludes metadata,
initialization, validation and OS control exchanges. Each process owns 360 bytes of
Aeolus backing storage and 832 bytes of pending-entry storage (the server reserves
but does not use RPC entries). The connection object is 264 bytes; these values do
not include all object fields, stack, mapped slots or kernel resources.

Output-full response retry did not occur (all response_full counters zero); its
retained-result code path is not independently qualified by these runs. The
deterministic request-full path did execute. No remote cancellation/exactly-once
claim, arbitrary peer-failure/reconnect, concurrent callback/registration, injected
EINTR timeout retry, ignored Aeolus wake-write failure, hardware/RTOS behavior,
new endurance, or final all-three Ouroboros acceptance is established.

`qualified-7cd0d42.tar.gz` retains all raw logs, original checksums, source archive,
binary, build/link commands, manifest/results and dependency licences. It was
re-read and all original output/binary checksums verified. The reviewed SDK archives
are retained externally, not duplicated here.

`development-17c0ea6.tar.gz` preserves the earlier passing accounting checks with
periodic 1 ms progress and redundant notifications. It is explicitly superseded
for integration-efficiency acceptance. Its nominal RPC copy total omits retry
encoding; the final result rows correct that accounting. The intermediate strict
compiler diagnostic for missing printf arguments while adding idle counters is
retained separately; it was fixed before final build/execution. This is a fixture
development diagnostic, not an Aether/Aeolus runtime failure.

No dependency or frozen Aether runtime/build/package input changed. No main
branch update, publication or campaign interruption was performed.

Both modes use two capacity-four shared lanes, eight client pending entries, no
transport staging payload queue and one retained server result. The Aeolus mode
uses three descriptor watches, eight source slots, two timer slots and zero
deferred-work slots. Across three process-pair repetitions, standalone recorded
10 timer callbacks and 138 voluntary / 0 involuntary context switches; Aeolus
recorded 12 timer callbacks and 128 voluntary / 2 involuntary context switches.
Each mode's three idle probes recorded exactly three deadline callbacks, zero
source callbacks and three wait cycles in total. These small scheduling-dependent
observations establish accounting only, not overhead superiority.

The retained final output directory was `/tmp/aether-aeolus-7cd0d42`; its runner
was invoked at nice 10 with the exact fixture revision above, the two archived
SDKs identified by the manifest, and `--output /tmp/aether-aeolus-7cd0d42`.
The archived `commands.json` records the actual build and execution commands.

# Persistent Linux process campaigns

These three standalone workloads exercise public Aether APIs with real child
processes. Each run has a deterministic payload seed, monotonic duration, optional
operation limit, terminal JSON and nonzero exit on integrity/accounting failure.
No eight-hour run is authorized or started by adding these fixtures.

- `shared`: two shared regions, a persistent child remapped at different virtual
  addresses, batches of 16 messages checked in both directions. Responses use
  reverse order. Accepted sends must equal received replies and 16 times batches.
- `rpc`: the same persistent mappings, child and bounded 16-slot tracker. Each
  batch submits 16 concurrent requests directly to shared memory, cancels two,
  expires two using an injected logical clock, receives responses in reverse order,
  and takes every terminal result. Exactly twelve respond, two cancel and two time
  out; four late replies are rejected. A seventeenth pending submission must fail
  with `full`. All request identity, payload and application-status bytes are checked.
- `lifecycle`: one persistent native Linux listener and reusable connection object.
  Each generation connects a fresh child using actual Unix control sockets,
  shared mappings and eventfds. After a checked publication, alternating cycles exercise normal producer
  shutdown/exit or deliberate SIGKILL. The parent reaps the peer, observes closure,
  rejects new sends and closes local resources. Normal and killed exits are counted
  separately and their sum must match completed cycles.
  Descriptor counts must return to the listener baseline every cycle. The next
  unique generation rejects the previous generation's borrowed sender. All local
  accesses are quiescent before close. A persistent ownership ledger and publisher
  also retain a resource in a fixed shared buffer pool across lease lifecycle tests.
  Each cycle publishes two descriptors to a persistent shared queue; the child
  consumes one, reads the mapped data and confirms consumption without disclosing
  its held lease identity. Another borrower (the parent) retains a live lease.
  After normal exit or kill plus wait4, the parent stops/drains the subscription,
  releases the producer, verifies retirement is denied without explicit quiescence
  authorization, then retries `retire_borrower` with that proof. The live borrower's
  lease blocks reclaim and cannot be retired by the recovery policy. Its later
  explicit release injects one reclaim failure, leaving a pending resource that
  is successfully retried. Resource generations increase without rebuilding the
  ledger. Every cycle creates three leases, drains one, retires one held lease,
  and explicitly releases one live lease; all resource and lease totals balance.
  The reclaim callback returns the fixed pool slot to reuse rather than unmapping
  the persistent pool. There are no DMA devices in this fixture; wait4 proves CPU
  quiescence only, and this makes no claim about device revocation.

There is no periodic whole-runtime reconstruction. Replacing a terminated peer's
connection is the intentional lifecycle operation. Shared and RPC modes create
exactly one child and pair of mappings per campaign. Batch arrays are bounded
scratch space, not a replacement tracker. Child exit is checked and reaped; failure
cleanup kills an outstanding child. Progress waits have five-second watchdogs,
and CTest cases have external 20-second deadlines. Lifecycle preflight runs for
four seconds to cover normal exit, kill and reconnect. Children receive SIGKILL
if their parent dies, including a parent-death race check immediately after fork. The executable does not use
worker threads or a receiver staging queue.

The default one-millisecond pause after each shared/RPC batch, one-second pause
after each lifecycle cycle, and `nice(10)` reduce host interference. Poll retries also sleep 50 microseconds rather than busy-spin. These
are paced endurance fixtures, not maximum-throughput benchmarks. A campaign clock
can overrun by bounded completion/drain time. `--operations` may end early;
`duration_met` must be checked before claiming duration completion. Parent RSS is
sampled after each operation and at termination. Child peak RSS is collected by
`wait4`; it is not a continuously sampled child leak trace. RSS and descriptor
stability do not prove absence of allocations; allocation interception is false.
Linux glibc `mallinfo2().uordblks` reports parent allocator occupancy initially,
after each operation and finally, with min/max bytes. This is not a count of all
allocations and excludes mapped buffers/kernel resources; it is named separately
from RSS. This harness currently requires glibc with mallinfo2 (2.33 or newer).

## Build and test

```sh
cmake -S qualification/processes -B /tmp/aether-process-campaign \
  -DAETHER_SOURCE_ROOT="$PWD" -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-process-campaign -j2
ctest --test-dir /tmp/aether-process-campaign --output-on-failure
/tmp/aether-process-campaign/aether_process_campaign --mode rpc \
  --seconds 2 --seed 20261210 --pace-us 1000 --report /tmp/rpc-terminal.json
```

Omit `AETHER_SOURCE_ROOT` and supply `CMAKE_PREFIX_PATH` to use installed core,
protocol, shared-memory and Linux IPC packages. Native sockets must be permitted
by the execution environment; sandbox denial is not a transport qualification
result. This directory does not change root CMake or the root build script.

## Revision-pinned evidence

```sh
qualification/processes/run.sh --revision COMMIT_CONTAINING_THIS_DIRECTORY \
  --mode lifecycle --seconds 10 --seed 20261210 --output /tmp/lifecycle-pinned
```

The runner archives exact committed source, builds in a new output directory,
executes all three short preflight cases, then runs the selected workload. It
preserves source and executable SHA-256 hashes, revision, seed, pacing, platform,
CMake/build logs, preflight logs, campaign log, exit status and terminal JSON.
`--development` snapshots working files instead and explicitly marks the evidence
not commit-pinned; it cannot be combined with `--revision`. Default duration is ten
seconds. Only the principal feature-freeze workflow should explicitly request
`--seconds 28800`; three separate runs are required to qualify all modes for that
duration. Missing terminal JSON or a failed exit is not a successful campaign.

## Short development observations

The preserved `evidence/development-*` snapshots were built with GCC 11.4 Release
and seed 20261210. Each runner's native preflight passed 3/3. Shared mode completed
1,560 batches in two seconds (24,960 checked messages in each direction). RPC
completed 1,547 batches (24,752 requests: 18,564 responses, 3,094 cancelled, 3,094
timed out, 6,188 late rejections and 1,547 bounded-table full rejections). Lifecycle
completed four cycles in four seconds: two normal exits, two killed peers, four
reaps/reclamations and three stale-sender rejections, approximately one cycle/sec.
All runs reported zero integrity failures and equal initial/final descriptor counts
(4). Parent glibc allocator occupancy remained unchanged within each run; RSS rose
from 2,896 KiB to 3,028 KiB for shared/RPC and 3,092 KiB for lifecycle. These small
short-run changes are reported, not called a leak-free proof.

These are explicitly development snapshots, not commit-pinned or eight-hour
acceptance results. Their manifests preserve the exact archived source and binary
hashes; subsequent documentation/evidence additions do not change those samples.

The subsequent `development-lease-recovery-*` sample extends lifecycle coverage
to held leases. Native preflight remained 3/3. In 4.009 seconds it completed four
cycles (two normal exits and two kills), registered/reclaimed four resources and
created twelve leases: four queued releases, four held-lease retirements, four
live-borrower releases. Eight retirement denials and four failed-reclaim retries
were checked; integrity failures were zero. The same ledger, publisher, queue and
shared data pool persisted throughout. FD count returned from 4 to 4; parent glibc
occupancy stayed at 74,976 bytes, and sampled parent RSS ranged 2,916–3,124 KiB.
This remains short development evidence, with no endurance/device-revocation claim.

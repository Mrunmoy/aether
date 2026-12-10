# Independent endurance qualification

The canonical entry point is:

```sh
tools/build.sh soak shared 10 COMMIT
tools/build.sh soak rpc 10 COMMIT
tools/build.sh soak lifecycle 10 COMMIT
tools/build.sh soak stream 10 COMMIT
tools/build.sh soak daq 10 COMMIT
```

Each command builds an exact committed snapshot, runs its short preflight where
provided, and retains source/binary hashes, configuration and terminal results in
a fresh temporary evidence directory printed by the runner. Dirty source is not
included. All five workloads run at reduced scheduling priority. Shared/RPC and
lifecycle workloads are additionally paced; stream parsing is a continuous CPU
workload. Use the individual runners for explicit output directories or seeds.

These defaults are smoke tests. After feature freeze and passing correctness
qualification, each of the five campaigns must run continuously for 28,800 seconds
against the same frozen runtime revision. Total required campaign time is forty
hours; concurrent runs must disclose contention and cannot serve as primary
latency benchmarks. Do not add together restarted short runs. Retain each raw
result, verify successful exit and actual duration, account for final draining,
and inspect integrity, resource, lease, process and memory observations. An
interrupted or failed campaign must be investigated and rerun in full after any
relevant fix. No eight-hour completion is claimed by these commands or fixtures.

Runtime contexts persist throughout the campaigns. Lifecycle deliberately replaces
terminated peers while retaining its listener and ownership ledger; this is the
operation under test. See each campaign README for precise resource observations
and limitations. RSS stability is not proof of zero allocations.

These independent campaigns do not replace final integration with qualified,
independently installed Aeolus and Ouroboros packages. The required integrated
workload and queue/copy/thread accounting are specified in
[the integrated acceptance contract](../docs/INTEGRATED_ACCEPTANCE.md).

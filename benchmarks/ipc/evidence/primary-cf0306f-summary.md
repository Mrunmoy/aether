# Finite IPC measurement evidence

Harness commit: `cf0306f40458ef97e2320af9a0323a20d2e5f78b`; installed SDK commit: `0cb53c81b1674982998cc693d07759826958f97e`.

All 12 runs passed, each with 1,000 warmup and 10,000 measured exchanges. Processes were untraced, nice10, and unpinned. The RPC case uses 32-byte application payloads/window8 and is not a matched-payload baseline comparison.

Host: Intel(R) Core(TM) i7-8700K CPU @ 3.70GHz; governor(s): powersave; initial loadavg: 15.18 11.69 9.75 25/3805 1592530.

Values below are ranges across three independent runs; no samples or outliers were removed.

| Case | Forward p50 (us) | Reply p50 (us) | RTT/completion p50 (us) | RTT/completion p99 (us) | Worst max (us) | Exchanges/s |
|---|---:|---:|---:|---:|---:|---:|
| aether (64 bytes) | 4.287–4.905 | 4.275–4.892 | 8.702–9.905 | 487.174–1461.630 | 28466.100 | 14611–26777 |
| direct (64 bytes) | 4.315–4.635 | 4.255–4.661 | 8.124–9.411 | 52.893–877.870 | 29250.502 | 25071–62840 |
| seqpacket (64 bytes) | 6.420–6.554 | 6.388–6.527 | 12.938–13.135 | 1879.986–2843.738 | 48371.366 | 10949–11758 |
| rpc (32 bytes) | 12.791–13.142 | 8.236–8.998 | 22.528–22.954 | 71.959–140.589 | 8603.524 | 166920–182892 |

The busy, non-isolated host and unpinned execution constrain interpretation; no superiority claim follows. Per-run p50/p95/p99/max, CPU/context-switch/RSS/call inventories, and source-derived copy accounting remain in results.json. All individual timing/CPU samples remain in CSV files. environment.json records source/SDK/binary hashes and compiler commands. SHA256SUMS covers the evidence files.

Raw directory: `/tmp/aether-ipc-primary-cf0306f`; run log: `/tmp/aether-ipc-primary-cf0306f.log`.

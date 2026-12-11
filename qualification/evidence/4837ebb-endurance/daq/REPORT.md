# Daq eight-hour endurance report

**Passed independent Linux endurance.** Frozen revision `4837ebb22b55e2f71282a32a65f57d23179eef22`; required duration 28,800 seconds; measured duration **28802.512837 seconds**. The runner exited zero. This is one continuous run, not accumulated shorter runs.

One producer and four consumers produced and reclaimed **1,152,000 shared 4,096-byte blocks**. The scheduled volume is 160 KiB/s for 28,800 seconds. Scheduler catch-up is permitted; this total does not establish uniform real-time spacing. Final resources and leases are zero; peaks were 68/128 resources and 73/512 leases.

| Consumer | Accepted blocks | Rejected blocks | RPC requests | Responses | Cancelled | Expired |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 1,152,000 | 0 | 115,200 | 57,600 | 28,800 | 28,800 |
| 1 | 938,892 | 213,108 | 115,200 | 57,600 | 28,800 | 28,800 |
| 2 | 1,152,000 | 0 | 115,200 | 57,600 | 28,800 | 28,800 |
| 3 | 1,152,000 | 0 | 115,200 | 57,600 | 28,800 | 28,800 |

Storage exercised 5,761 stalls. Every consumer decoded all accepted typed RPCs, verified successful responses and preserved response outputs for cancellation/expiry. Late replies balance cancelled and expired operations. All children exited zero and were reaped before ownership cleanup.

The first attempt was interrupted with observed exit 143 and no terminal report. Its duration is excluded; this report covers the fresh full service-managed run. The interruption cause is not established.

The platform fixture uses four transport lanes per consumer (publication, ACK, request, response), fixed ownership tables, four consumer eventfds and one producer eventfd. There is no receiver/staging thread; all five processes report one thread. Acquisition payloads remain in shared memory; descriptors and acknowledgements are copied. The separate control lanes keep RPC responsive during storage stalls. This fixture models consumer work, without hardware, filesystem or network I/O. Actual Aeolus/Ouroboros integration remains a separate acceptance gate.

Parent context switches: 2,807,020 voluntary / 29,036 involuntary. Per-consumer counts are retained in `terminal.txt` and `verification.json`. These include application waits and scheduler behavior and do not establish minimum overhead.

## Integrity and memory

Integrity failures: **zero**. Actual terminal accounting, source and binary hashes are retained alongside this report and independently checked by `../verify.py`.

480 heartbeats retain peak RSS observations [3328, 3584] KiB; terminal parent peak is 3584 KiB. Consumer peaks are [896, 1024, 896, 768] KiB. Peak RSS is distinct from current resident memory.

These observations show bounded recorded memory over this run; they do not prove zero allocations or exclude every leak. Process campaigns preserve sampled ranges rather than a complete RSS time series. Allocation instrumentation is separate qualification evidence.

## Scope

All five campaigns ran concurrently at reduced scheduling priority. This is correctness endurance evidence, not an isolated performance benchmark. The source revision, raw logs, binary, build outputs and interrupted attempts are retained losslessly in `../raw-evidence.tar.gz`; `../RAW_FILE_SHA256.json` inventories each retained file. No native macOS/Windows, physical-device timing, or completed ecosystem integration is claimed.

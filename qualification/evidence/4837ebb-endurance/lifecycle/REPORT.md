# Lifecycle eight-hour endurance report

**Passed independent Linux endurance.** Frozen revision `4837ebb22b55e2f71282a32a65f57d23179eef22`; required duration 28,800 seconds; measured duration **28800.253157 seconds**. The runner exited zero. This is one continuous run, not accumulated shorter runs.

28,759 peer generations completed: 14,380 normal exits and 14,379 deliberate kills, all reaped. All 28,759 resources were reclaimed. 86,277 leases balance across queued release, held-lease retirement and live-borrower release (28,759 each). 28,758 stale senders, 57,518 unauthorized retirements, and 28,759 reclaim retries were checked.

## Integrity and memory

Integrity failures: **zero**. Actual terminal accounting, source and binary hashes are retained alongside this report and independently checked by `../verify.py`.

RSS initial/final/minimum/maximum: **2928/3112/2928/3136 KiB**. Final minus initial: +184 KiB; observed span: 208 KiB.

Descriptors returned from 4 to 4. Sampled glibc allocated occupancy remained 74,960 bytes throughout. Child peak RSS: 772 KiB. The runtime was not reconstructed; lifecycle peer replacement is the operation under test.

These observations show bounded recorded memory over this run; they do not prove zero allocations or exclude every leak. Process campaigns preserve sampled ranges rather than a complete RSS time series. Allocation instrumentation is separate qualification evidence.

## Scope

All five campaigns ran concurrently at reduced scheduling priority. This is correctness endurance evidence, not an isolated performance benchmark. The source revision, raw logs, binary, build outputs and interrupted attempts are retained losslessly in `../raw-evidence.tar.gz`; `../RAW_FILE_SHA256.json` inventories each retained file. No native macOS/Windows, physical-device timing, or completed ecosystem integration is claimed.

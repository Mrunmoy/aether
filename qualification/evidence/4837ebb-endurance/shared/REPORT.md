# Shared eight-hour endurance report

**Passed independent Linux endurance.** Frozen revision `4837ebb22b55e2f71282a32a65f57d23179eef22`; required duration 28,800 seconds; measured duration **28800.002390 seconds**. The runner exited zero. This is one continuous run, not accumulated shorter runs.

21,925,669 persistent batches verified 350,810,704 messages in each direction across two shared mappings at different virtual addresses. The single persistent child exited normally and was reaped.

## Integrity and memory

Integrity failures: **zero**. Actual terminal accounting, source and binary hashes are retained alongside this report and independently checked by `../verify.py`.

RSS initial/final/minimum/maximum: **2940/3056/2940/3080 KiB**. Final minus initial: +116 KiB; observed span: 140 KiB.

Descriptors returned from 4 to 4. Sampled glibc allocated occupancy remained 74,960 bytes throughout. Child peak RSS: 516 KiB. The runtime was not reconstructed; the same child and shared mappings persisted throughout.

These observations show bounded recorded memory over this run; they do not prove zero allocations or exclude every leak. Process campaigns preserve sampled ranges rather than a complete RSS time series. Allocation instrumentation is separate qualification evidence.

## Scope

All five campaigns ran concurrently at reduced scheduling priority. This is correctness endurance evidence, not an isolated performance benchmark. The source revision, raw logs, binary, build outputs and interrupted attempts are retained losslessly in `../raw-evidence.tar.gz`; `../RAW_FILE_SHA256.json` inventories each retained file. No native macOS/Windows, physical-device timing, or completed ecosystem integration is claimed.

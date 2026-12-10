# Stream eight-hour endurance report

**Passed independent Linux endurance.** Frozen revision `4837ebb22b55e2f71282a32a65f57d23179eef22`; required duration 28,800 seconds; measured duration **28800.000031 seconds**. The runner exited zero. This is one continuous run, not accumulated shorter runs.

Two persistent C99 contexts completed 7,351,361,450 operations. They accepted 8,270,293,154 frames, rejected 918,961,093 deliberately malformed frames, accounted for 918,903,508 abandoned partial frames and exercised 918,964,198 backpressure refusals. Frame and byte totals balance exactly. No context was reconstructed.

The first attempt was interrupted with observed exit 143 and no terminal report. Its duration is excluded. This report covers the fresh full run under the retained user service. The interruption cause is not established.

## Integrity and memory

Integrity failures: **zero**. Actual terminal accounting, source and binary hashes are retained alongside this report and independently checked by `../verify.py`.

RSS initial/final/minimum/maximum: **2936/2936/2936/2936 KiB**. Final minus initial: +0 KiB; observed span: 0 KiB.

All 479 progress checkpoints reported 2,936 KiB RSS; context storage is 1216 bytes.

These observations show bounded recorded memory over this run; they do not prove zero allocations or exclude every leak. Process campaigns preserve sampled ranges rather than a complete RSS time series. Allocation instrumentation is separate qualification evidence.

## Scope

All five campaigns ran concurrently at reduced scheduling priority. This is correctness endurance evidence, not an isolated performance benchmark. The source revision, raw logs, binary, build outputs and interrupted attempts are retained losslessly in `../raw-evidence.tar.gz`; `../RAW_FILE_SHA256.json` inventories each retained file. No native macOS/Windows, physical-device timing, or completed ecosystem integration is claimed.

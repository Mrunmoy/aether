# Frozen ThreadX Linux simulator benchmark

Exact Aether revision `4837ebb22b55e2f71282a32a65f57d23179eef22`, pinned ThreadX
`4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae`. Finite run: 500 samples per four
modes, 64 warmups per mode, seed 20261210, plus 512 clock-pair samples.
The archived verifier recomputed all 2,512 samples and every nearest-rank
p50/p95/p99/maximum distribution. `summary.json` records payload/accounting success.
Original source archive and binary checksums passed; artifacts remain in
`/tmp/aether-threadx-final-4837ebb`. No binaries or source tarballs are copied here.
Build/configuration logs are losslessly compressed; `SHA256SUMS` covers all local
evidence. Recheck with `python3 verify.py .` and `sha256sum -c SHA256SUMS`.

Native queue versus Aether channel uses the same 32-byte payload, one outstanding
message, and common native synchronization. Native semaphore versus endpoint
callback uses the same payload-free synchronization conditions. All four paths
observe Linux simulator scheduling, not physical MCU timing. Raw distributions
are retained without a performance ranking or portability claim: tails reached
2.96–5.97 ms while medians were approximately 101–102 microseconds.

Queue-plus-storage footprint was 272 bytes for each implementation; endpoint state
was 88 bytes. Both pthreads used SCHED_OTHER policy 0 / priority 0 and reserved 8 MiB host
stacks. Peak RSS was 3,328 KiB; actual stack high-water is unsupported. Wrapped allocator
references recorded zero allocations/frees in measured intervals only, not across
the entire simulator/process. Common synchronization, sample storage and simulated
stack arrays are reported separately in `summary.json`.

This finite commit-pinned host-simulator evidence is independent of endurance
campaigns and provides no native MCU latency, stack-high-water, whole-process
allocation-freedom or relative superiority claim. Preservation did not rerun the
benchmark, edit runtime code, or change the frozen revision.

# Primary host IPC evidence

`primary-cf0306f.tar.gz` preserves the original untraced finite measurement output
losslessly: all twelve raw CSV sample files, per-run JSON/logs, results/environment,
original checksums, configure/build logs, outer execution log, the exact benchmark
executable, compile commands and committed harness source. No observations were
removed or regenerated. Readable result/environment/summary copies accompany it.

Harness commit: `cf0306f40458ef97e2320af9a0323a20d2e5f78b`.
Installed aggregate Linux SDK commit:
`0cb53c81b1674982998cc693d07759826958f97e`.
The SDK archive and executable SHA-256 values are in `environment.json`. The SDK
binary archive is not duplicated here; its exact identity remains explicit.

Each of four modes ran three times with 1,000 warmup and 10,000 measured exchanges.
The first three modes use 64-byte application messages and one outstanding
exchange. RPC is separate: 32-byte application payloads, pending window eight,
48-byte requests and 52-byte responses. Both processes checked `TracerPid=0`, ran
at nice10 and used inherited unpinned CPU masks. The host was busy (initial load
15.18 on an i7-8700K, powersave governor); high-tail variation is retained. These
measurements do not establish superiority, isolated-host limits, or latency SLOs.

Verify the preserved archive without executing its binary:

```sh
cd benchmarks/ipc/evidence
sha256sum -c SHA256SUMS
mkdir /tmp/aether-ipc-evidence
# Use a fresh destination; this archive contains only files and relative paths.
tar -xzf primary-cf0306f.tar.gz -C /tmp/aether-ipc-evidence
cd /tmp/aether-ipc-evidence
sha256sum -c EVIDENCE_SHA256SUMS
sha256sum -c SHA256SUMS
```

The outer checksums cover the bundle and readable copies. The bundle's
`EVIDENCE_SHA256SUMS` covers all original output plus source/binary additions;
its original `SHA256SUMS` remains byte-for-byte unchanged. The gzip header has no
filename/timestamp, and tar metadata is normalized to the harness commit epoch.
See `../README.md` and the embedded exact-source README for measurement boundaries,
logical copy accounting, scheduling limits and interpretation.

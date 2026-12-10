# Five completed eight-hour campaigns

All five independent Linux endurance campaigns passed on frozen runtime
`4837ebb22b55e2f71282a32a65f57d23179eef22`. Each ran continuously for at least
28,800 seconds, exited zero, and passed terminal integrity/accounting checks.
Known persistent parent/child processes are absent; lifecycle children were
individually reaped by the checked workload. No whole-runtime reconstruction
shortened the required duration.

| Campaign | Measured seconds | Main result | Detailed report |
| --- | ---: | --- | --- |
| Shared communication | 28800.002390 | 350,810,704 messages each direction | [Shared](shared/REPORT.md) |
| Asynchronous RPC | 28800.000564 | 349,142,960 requests with exact terminal accounting | [RPC](rpc/REPORT.md) |
| Lifecycle recovery | 28800.253157 | 28,759 generations; 86,277 balanced leases | [Lifecycle](lifecycle/REPORT.md) |
| Incremental stream | 28800.000031 | 7,351,361,450 operations; exact byte/frame accounting | [Stream](stream/REPORT.md) |
| Multi-process DAQ | 28802.512837 | 1,152,000 blocks produced and reclaimed; zero remaining leases/resources | [DAQ](daq/REPORT.md) |

All integrity-failure counters are zero. Shared/RPC/lifecycle descriptors return
to their initial count, and sampled glibc allocation occupancy remains unchanged.
Their initial-to-final RSS increases are 116/96/184 KiB, with total sampled spans
140/140/208 KiB; this is reported rather than called perfectly flat memory.
Stream RSS is 2,936 KiB throughout 479 checkpoints. DAQ heartbeat peak RSS moves
from 3,328 to 3,584 KiB and its final parent peak is 3,584 KiB. These are bounded
observations, not proof of zero allocations or exclusion of every possible leak.

The three process runners finished at 11:45:14–15 UTC on 2026-12-10. Stream
finished at 11:56:52 UTC and DAQ at 11:57:01 UTC. The original stream and DAQ
attempts ended with observed exit 143 and missing terminal reports. Their cause
is unestablished and their time is excluded; full replacement runs used transient
user services. Both interrupted attempts are retained without relabeling them.

## Retained and replayed evidence

- `raw-evidence.tar.gz` retains 2,799 qualification file/link entries from the evidence
  root, including exact source snapshots, binaries, build configuration/output,
  installed DAQ SDK, generated contracts, raw checkpoints and interrupted runs.
  Internal tool-session/recovery-location metadata remain only in private recovery;
  public campaign and cleanup summaries retain the relevant execution outcomes.
- `RAW_FILE_SHA256.json` records file sizes/hashes or symbolic-link targets.
- `verification.json` contains the independently checked terminal records and
  scoped memory observations. `verify.py` checks actual elapsed duration,
  exercised coverage, accounting, complete DAQ hash inventory and exact Git
  source archives. It does not execute the preserved binaries.
- `archive-replay.json` records fresh extraction, verification of every retained
  entry and byte-identical regenerated verification output.
- `cleanup-observation.json`, `service-terminal-state.txt` and
  `campaign-index.json` retain process/service outcomes and interruption history.
- `SHA256SUMS` covers the retained deliverables. Original runner manifests keep
  their original absolute paths; the verifier maps DAQ paths into the extraction.

To inspect/recheck in a fresh directory:

```sh
tar -xzf raw-evidence.tar.gz -C /path/to/empty-directory
python3 verify.py /path/to/empty-directory/raw --repository /path/to/aether
```

The repository must contain the frozen commit. The five reports and verifier were
reviewed against the frozen workload; the verifier also requires positive stream
coverage and the exact DAQ scheduled volume, not just a successful status field.

## Scope and remaining acceptance

The campaigns ran concurrently at reduced scheduling priority. They establish
independent correctness endurance, not isolated latency, physical-device timing,
native macOS/Windows qualification, or completed Aeolus/Ouroboros integration.
DAQ reports one thread per process and real context-switch counts, but those
counts include application waits and scheduler behavior and are not a minimum
overhead claim. Final integrated acceptance and publication remain deferred.

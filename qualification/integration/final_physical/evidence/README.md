# Retained final physical evidence

These archives are local Git-tracked artifacts. They preserve the completed
campaign beyond the lifetime of its `/tmp` working directories. Nothing has been
pushed or published. Inventory files record every member's size/SHA-256 and the
archive SHA-256. Verification rejects missing, duplicate, extra or nonregular
members; both inventories passed after creation. The campaign was also freshly
extracted and all four workload verifiers passed on the extracted files.

| Archive | Inventory | Contents |
|---|---|---|
| `campaign-01.tar.gz` | `campaign-01-inventory.json` | 51 closed files: supervisor spec/checkpoints/results, raw UART, raw all-sample A latency, per-lane manifests/results, MCU ELFs and B source snapshot |
| `supporting-evidence.tar.gz` | `supporting-inventory.json` | 907 files: independent final verifiers/scripts/results, repeated observations, provenance/packages, build/source records, finite/failed development captures, regression logs, isolated post-format checks and replay results |

Archive roots are `campaign-01/` and `supporting/`. Internal tool-session recovery
metadata and Python bytecode caches are excluded. The campaign supervisor PID in
its normal run manifest is retained as process evidence. Original absolute paths
inside manifests identify the execution environment; archive-relative mappings
below locate the retained bytes. Old results are never relabeled as a newer build.

## Replay without hardware

From a checkout containing this report:

```sh
python3 qualification/integration/final_physical/campaign/verify_archive.py \
  qualification/integration/final_physical/evidence/campaign-01-inventory.json --prefix campaign-01
python3 qualification/integration/final_physical/campaign/verify_archive.py \
  qualification/integration/final_physical/evidence/supporting-inventory.json --prefix supporting
mkdir -p /tmp/aether-evidence-replay
 tar -xzf qualification/integration/final_physical/evidence/campaign-01.tar.gz -C /tmp/aether-evidence-replay
python3 qualification/integration/final_physical/h743_a/verify.py \
  --capture /tmp/aether-evidence-replay/campaign-01/h743_a/capture \
  --host /tmp/aether-evidence-replay/campaign-01/h743_a/host \
  --minimum-seconds 28800 --output /tmp/aether-evidence-replay/a-verification.json
python3 qualification/integration/final_physical/h743_b/verify_combined.py /tmp/aether-evidence-replay/campaign-01/h743_b
python3 qualification/integration/final_physical/raspberry_pi/verify.py /tmp/aether-evidence-replay/campaign-01/pi2b
python3 qualification/integration/final_physical/raspberry_pi/verify.py /tmp/aether-evidence-replay/campaign-01/pi3b
```

The independent A `supporting/a-final/recompute_latency.py` accepts `--raw`,
`--result` and `--output` paths and recomputes all-sample statistics from the closed
latency binary. Audit scripts with recorded original paths can be inspected or
pointed to their mapped extraction directories; original-path existence is not
claimed on another host.

## Supporting archive mapping

- `a-final/`, `b-final/`, `pi/final-verification/`: independent terminal, histogram,
  ownership, source/binary and scoped allocation checks; lane reports.
- `root-verification/`: independent duration calculation, all 30 frozen input
  rehashes and MCU handle/lock cleanup census.
- `a-observations/`, `b-observations/`: read-only live audits, formatting comparison
  and historical Aeolus runner compatibility proof.
- `a-build/`, `b-build/`: frozen source archive, build manifests, maps/configuration,
  compiler/build/symbol records. MCU ELFs are also in the campaign archive.
- `a-preflights/`, `b-runs/`, `pi/`: finite executions, historical failed/superseded
  attempts and generated/host fixture material, including both-Pi-to-both-MCU
  finite paths. Preliminary attempts contribute no accepted campaign duration.
- `packages/`, `provenance/`: downloaded Aether source, Aeolus packages/checksums,
  Ouroboros package/checksum and independent exact-release content comparison.
- `regression/`, `installed/`: exact commands and outcomes for the canonical
  runtime and freshly extracted installed SDK checks, including failed attempts.
- `b-post-style/`, `pi/post-format-validation/`: style-only compilation and
  separate finite Pi results, including the optional ThreadX header probe failure.
- `replay/`: successful verifier outputs from fresh campaign extraction.

Additional compact evidence stays in each lane's `evidence/` directory and the
review/regression subdirectories. Full executed Aether qualification source is
preserved by commits `9c159d6`, `078e6f4` and their source snapshots. External kernel
revisions/archive hashes are pinned by the build manifests; they are not asserted
to be new published Aether dependencies or embedded wholesale in this archive.

[Hardware release](hardware-release.json) records that all four allocations were
relinquished after zero-handle/process checks. The completed campaign firmware
remains loaded on both MCUs; no automatic restoration or reset was performed.

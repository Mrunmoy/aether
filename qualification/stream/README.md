# Persistent stream correctness campaign

This Linux host campaign exercises two persistent caller-owned C99 stream contexts
and the shared C99 wire codec. It does not reconstruct either context during a
campaign. Explicit RX resets occur only for modeled transport interruption; those
abandoned partial frames are counted separately from accepted complete frames.
No UART, USB device, physical board or external ecosystem library is involved.

Each deterministic seeded operation chooses bounded chunked valid transfer,
ready-frame backpressure, interleaved partial transfers across both contexts,
malformed CRC rejection followed by valid recovery, explicit partial-input
interruption/reset, or noise followed by valid recovery. Every accepted frame is
checked against expected generation, correlation, contract, length and all payload
bytes. Each call offers at most 17 bytes. Buffers remain fixed throughout execution.

The terminal report requires exact accounting:

- Prepared valid frames = accepted frames + interrupted frames abandoned before acceptance.
- Parser rejections = deliberately malformed frames.
- Offered bytes = consumed bytes + one-byte backpressure refusals.
- No expected frame or buffered bytes remain after a successful operation.

Failure stops the run, increments integrity/accounting failure counts and exits
nonzero. Operation counts identify the completed deterministic prefix for replay.
The wall duration uses a monotonic clock. `--operations` is an optional early limit
for deterministic short tests; a report stopped by that limit must not be described
as completing its requested duration. Reporting includes `duration_met` explicitly.

## Build and short validation

Use an installed protocol package:

```sh
cmake -S qualification/stream -B build/stream-campaign \
  -DCMAKE_PREFIX_PATH=/your/aether/sdk -DCMAKE_BUILD_TYPE=Release
```

Or build the C sources in this checkout:

```sh
cmake -S qualification/stream -B build/stream-campaign \
  -DAETHER_PROTOCOL_SOURCE="$PWD/protocol" -DCMAKE_BUILD_TYPE=Release
cmake --build build/stream-campaign
ctest --test-dir build/stream-campaign --output-on-failure
build/stream-campaign/aether_stream_campaign --seconds 2 --seed 20261210 \
  --report /tmp/stream-terminal.json
```

An enclosing build may provide an existing `aether::wire` target. The standalone
campaign has its own CMake entry point and is not added to the root build script.
It requires Linux `/proc/self/statm`; inability to sample memory fails qualification
rather than silently omitting it. There are no package downloads.

## Revision-pinned runner

`qualification/stream/run.sh` builds from a fresh Git archive containing only
`protocol/` and `qualification/stream/`, resolves an exact commit, hashes that source
archive and the resulting binary, runs the short preflight tests, and starts the
requested campaign. Output must be a new directory. The source snapshot, binary,
CMake cache, configure/build/preflight logs, campaign log, terminal JSON and manifest
remain together. The manifest records runner exit status even on failure. Missing
terminal JSON means incomplete/failed execution, never a pass.

```sh
qualification/stream/run.sh --revision COMMIT_CONTAINING_THIS_HARNESS \
  --seconds 10 --seed 20261210 --output /tmp/stream-pinned-short
```

For uncommitted development, `--development` archives working files and explicitly
marks evidence **not commit-pinned**. It cannot be combined with `--revision`.

```sh
qualification/stream/run.sh --development --seconds 2 --seed 20261210 \
  --output /tmp/stream-development-short
```

The default duration is ten seconds. An eight-hour run would use `--seconds 28800`
and no operation limit, but must only be started by the principal qualification
workflow after feature freeze. No eight-hour run has been launched for the evidence
in this directory. Preflight tests are separate processes; the actual campaign's
two contexts persist for its entire recorded duration. No periodic runtime rebuild
conceals resource accumulation.

## Memory and evidence interpretation

The harness samples current resident memory initially, once per second and at
termination; reports include initial/final/minimum/maximum KiB and fixed context
storage size. It performs no context or buffer growth. Process RSS can change due
to the host runtime and does not by itself prove absence of allocation or leaks.
Allocation interception is **not** enabled and is explicitly reported as false.
The report makes no physical-device timing or throughput comparison claim.

The committed `evidence/development-*` files are short development observations,
not release acceptance or endurance results. The two-second sample completed
581,314 operations, accepted 653,856 complete frames, rejected 72,946 deliberately
malformed frames, accounted for 72,599 interrupted partial frames, and reported
zero integrity failures. Initial/final/minimum/maximum RSS were all 2,952 KiB in
that run. Its manifest identifies a development snapshot and exact source/binary
hashes. Source changes after that snapshot do not retroactively alter its evidence.

## Bounded shared-C stream fuzzing

The optional libFuzzer harness drives the C parser in bounded chunks, verifies
complete accepted frames by re-encoding through the same C codec, checks borrowed
view backpressure, drains buffered suffixes and resets explicitly. It caps input
at 4,096 bytes. The checked-in seed is the existing independent 39-byte wire vector;
fuzzer corpus growth occurs in a separate evidence directory, never in the source
seed directory.

```sh
cmake -S qualification/stream -B build/stream-fuzz \
  -DAETHER_PROTOCOL_SOURCE="$PWD/protocol" -DAETHER_STREAM_BUILD_FUZZ=ON \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build/stream-fuzz
# Copy corpus/golden to a fresh writable corpus directory before running.
build/stream-fuzz/aether_stream_fuzz -runs=100000 -max_len=512 \
  -seed=20261210 -rss_limit_mb=512 -timeout=2 /tmp/stream-fuzz-corpus
```

Clang instruments both the C implementation and the C++ fuzz harness with ASan and
UBSan. An installed prebuilt library is insufficient for that instrumentation;
fuzzing requires the source target. The preserved development sample completed
100,000 runs in five reported seconds with exit zero, no sanitizer diagnostic,
218 covered counters and 1,020 features. These are libFuzzer counters, **not a
source coverage percentage**. LibFuzzer's retained corpus and sanitizer runtime
raised its RSS to 61 MiB; that is distinct from the persistent campaign RSS report.
The fuzz manifest records source and binary hashes. This finite sample is not proof
that all malformed inputs or lifecycle sequences have been exhausted.

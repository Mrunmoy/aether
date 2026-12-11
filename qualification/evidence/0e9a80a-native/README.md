# Exact candidate native qualification

Source revision: 0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551.
Archive digest: source.json. Binary/library digests: binary-sha256.json.
Full raw logs are stored losslessly as deterministic gzip files. The binaries and
source archive remain in /tmp/aether-final-native-0e9a80a, not in this repository.
Commands, environment overrides, return codes and elapsed times: results.jsonl and individual logs.
SHA256SUMS checks every preserved evidence file; runner scripts are included.
Runner scripts are external to the archived source. Builds ran sequentially with two jobs.

- GCC full helper: 30/30 CTests; 139 IDL and 16 Python stream tests.
- GCC full address/undefined sanitizers with leak detection: 30/30 CTests; 139 IDL and 16 Python stream tests. Shared C ABI remains linked with --no-undefined and -z text.
- Hosted POSIX backend actual Linux primitive fixture: 1/1. This is not macOS native evidence.
- Core allocation-interception configuration: 12/12 tests. Ten C++ core executables link allocation interception; two pure-C protocol executables run alongside them.
- Clang20 thread sanitizer: 14/14 core/protocol/shared-thread/shared-RPC tests. Cross-process-only tests explicitly excluded: TSan is not interprocess race instrumentation. Thread fixture exchanges100000 messages per capacities1/16.
- Existing wire-codec libFuzzer harness:100000 iterations, seed20261210, max_len512, ASan/UBSan/leak detection; completed without findings. Exercises shared C codec through C++ facade, not incremental stream parser fuzz coverage.

Clang's initial compiler check selected an incomplete C++ library installation and failed to find-lstdc++; initial failure logs remain. The successful runs explicitly select installed GCC11 using --gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/11. This is a toolchain configuration correction, not a source edit.
Clang shared-ASan .so qualification is not claimed: that configuration requires an explicitly linked compatible runtime and loader path. GCC shared sanitizer qualification passed. Native macOS/Windows and physical MCU timing remain outside this evidence.
No8h endurance run, freeze, publication or production-source change was performed.

## Revision traceability

Read-only comparison through `4837ebb` found identical runtime/build blob entries
for core, protocol, portable C99 runtime, transports, examples, root CMake/helper,
CMake support and integrations, excluding documentation/evidence. The complete
repository diff outside documentation/evidence contains only `tools/package_arm.py`:
ARM archive metadata normalization. This does not extend execution qualification
to new package artifacts; it establishes that the qualified runtime sources and
build inputs above are unchanged. Exact revisions, changed-file list and checked
blob inventory digest are preserved in `revision-comparison.json`; the inventory
itself is `runtime-blob-inventory.txt`. No tests were rerun for this comparison.

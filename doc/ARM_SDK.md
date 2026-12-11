# Independently installed ARM SDKs

`tools/package_arm.py` creates separate static SDK archives for Cortex-M0,
Cortex-M0+, Cortex-M4, Cortex-M7 and Cortex-A9. Each contains the installed public
C++20 core, C99 wire protocol and C99 lite service runtime, their CMake package
exports, headers, licenses, an architecture/compiler/source manifest, a reusable
toolchain file and per-file SHA256 checksums. No compiler, OS, native transport,
Aeolus or Ouroboros is bundled. All profiles use the software floating-point ABI;
M4/M7 hardware-FPU configurations require separate qualification.

## Reproduce packages

Use an existing `arm-none-eabi` GCC/G++ toolchain, CMake, Git and tar on PATH.
QEMU with the `microbit` machine is required for the default Cortex-M0 execution
checks. No missing tool is silently skipped. From the source checkout:

```sh
python3 tools/package_arm.py --revision <full-commit-sha> \
  --output /tmp/aether-arm-sdk --jobs 2
```

The selected revision must contain `tools/package_consumers/arm`. SDK libraries
and consumer source are read from the same exact `git archive`; uncommitted
library changes are excluded. For development before committing the consumers,
`--development-consumer` explicitly uses working-tree consumers and labels the
report accordingly. Such evidence is not an exact-source consumer qualification.
`--targets m0 m4` restricts profiles. `--skip-m0-execution` explicitly downgrades
M0 to compile/link-only evidence; default behavior requires successful execution.
The output directory must be new or empty, and failures retain commands/logs for
review. The tool never downloads dependencies, edits repositories or publishes.

For each profile, the script installs the SDK, archives it, extracts it into a
separate prefix and configures two standalone consumers with `find_package`:

- C99 wire+lite, with no C++ compiler configured or C++ symbols in the executable.
- C++20 core+wire+lite, using public channel and asynchronous RPC APIs.

Both consumers link freestanding without a hosted standard runtime. Minimal
caller-supplied byte operations and compiler integer helpers are allowed. Every
installed archive is checked for allocation/thread/C++ exception-runtime symbols;
consumer images must have no unresolved or forbidden symbols. ELF attributes
must match the selected architecture. These checks establish package consumption
and basic functionality, not an exhaustive audit of all runtime paths.

Only the two M0 consumers execute in QEMU. They verify actual installed wire
framing, fragmented C99 service dispatch/response/cleanup, and (C++) bounded
channel/RPC completion and cleanup, ending with semihost PASS and exit zero.
M0+/M4/M7/A9 are compile-and-link checks only. The A9 link probe is not a BSP,
MMU/cache/interrupt setup or board boot image. No physical hardware or other
architecture execution is implied. Emulated execution is not final integrated
Aeolus/Ouroboros release acceptance.

## Consume an archive

Extract one architecture archive and use its toolchain consistently:

```sh
mkdir /tmp/aether-m4
tar -xzf aether-arm-m4.tar.gz -C /tmp/aether-m4
(cd /tmp/aether-m4 && sha256sum -c SHA256SUMS)
cmake -S /path/to/application -B /tmp/application-m4 \
  -DCMAKE_TOOLCHAIN_FILE=/tmp/aether-m4/share/aether-arm/toolchain.cmake \
  -DCMAKE_PREFIX_PATH=/tmp/aether-m4 -DCMAKE_BUILD_TYPE=MinSizeRel
```

Application CMake uses `find_package(aether_core 0.1 CONFIG REQUIRED)` and links
`aether::core`; pure-C applications instead find `aether_lite_core` and link
`aether::lite_core` (wire is a transitive dependency), or directly find/link
`aether_wire` / `aether::wire`. For the bundled C-only toolchain discovery path,
pass `-DAETHER_CONSUMER_C_ONLY=ON` and declare only `LANGUAGES C`. This avoids even
discovering a C++ compiler. Do not mix archive profiles, instruction modes,
floating ABIs or incompatible compiler ABIs. Each application supplies its own
board linker layout, startup, synchronization, storage and device integration.

The external `qualification.json` records compiler/tool versions, exact source
and consumer hashes, package hashes, linked-image sizes/hashes and the explicit
execution scope per profile. `SHA256SUMS` covers the source archive, SDK archives
and qualification report. Per-consumer symbols, ELF attributes, sizes and M0 run
logs remain alongside the packages; `commands.log` records the full process.

## Recorded local qualification

Commit `f31475f0faeb52783037a0bbb69867b4bb0c64bc` passed all ten installed-package
C99/C++ compile-and-link checks across the five profiles. Both M0 images executed
successfully in QEMU. Their text sizes were 5,228 bytes (C99) and 8,078 bytes
(C++); these basic consumers are not application memory budgets. Source, package
and image hashes, tool versions, symbol/ELF audits and M0 execution logs are in
[`tools/package_consumers/arm/evidence/f31475f`](../tools/package_consumers/arm/evidence/f31475f/RESULT.txt).
The other four profiles have no execution qualification in this record.

## Deterministic archive correction

Repeated builds of candidate `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551` found
that all five SDK archive hashes differed. All fifteen static libraries had
identical member payloads, but GNU ARM archive headers recorded build timestamps;
SDK checksum files and outer archives therefore differed. Consumer qualification
and both Cortex-M0 executions passed in each build, but SDK byte reproducibility
failed. This failure must remain part of the candidate record.

The packager now sets GNU `ar` deterministic mode for C/C++ archive creation and
append, and `ranlib -D` for index generation. It records the archiver/indexer tool
versions as well as compilers. The fix occurs during library construction; it
does not rewrite completed libraries to hide the original failed evidence.
A new exact-commit, two-build comparison is required before declaring the
corrected packages reproducible. See the candidate qualification record for the
actual comparison result; a successful single build is insufficient.

The corrected exact commit `4837ebb22b55e2f71282a32a65f57d23179eef22` subsequently
passed two independent full five-profile builds. All five SDK archives compared
byte-for-byte identical; all twenty installed C99/C++ consumer checks and four
M0 QEMU executions passed. Raw logs, manifests and comparisons are retained in
[the corrected reproducibility record](../tools/package_consumers/arm/evidence/4837ebb-reproducible/RESULT.md).

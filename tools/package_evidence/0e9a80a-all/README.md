# Candidate input: eight SDKs and installed examples

Exact source: `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`.
Packaging script blob: `830baff8d3c2efe4c31dfb2b2b7cd5014918c845`.
All builds consume a fresh `git archive` extraction, never subsequent working-tree
changes. This is candidate-input qualification, not a release freeze or publication.

Two independent finite native Linux runs execute:

```
AETHER_PACKAGE_SDKS=core,lite,shared,linux,byte,idl,python,hosted-dev \
 python3 tools/release_gate.py package \
 --sha 0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551 \
 --out /tmp/aether-sdk-0e9a80a-all-run1
# Repeat with --out /tmp/aether-sdk-0e9a80a-all-run2
python3 /tmp/aether-sdk-0e9a80a-extra-consumers.py
```

`extra-consumers.py` is the exact additional runner used, preserved here. It
extracts source/core/lite/IDL/Linux from run1, builds all four portable examples
with optional blocking convenience ON and OFF, runs both sets (4/4 each), and
checks Aether CMake resolution stays under extracted prefixes. It separately
builds and executes the hosted shared-library process consumer with only the C
language enabled (1/1), verifies no C++ compiler was configured, and captures the
actual verbose C link command, ELF dynamic tags, SONAME, and exported symbols.
The packaging runs themselves additionally execute both static and shared hosted
C consumers (2/2); the static target requires a C++ final linker/runtime.

Each package run passed native build test groups: core 12, lite 3, standalone
shared 2, Linux aggregate 23, byte stream 3, hosted development 1; generator pytest
139; extracted native/library consumers; generated C++/C99 and Python/C99
interoperability 2; and extracted Python stream/CLI tests 16. No required tests
were skipped. Harmless CMake warnings about an unused install-libdir variable in
language-free tooling projects remain visible in the raw logs.

The eight SDK archives are core-wire, lite-c99, shared-memory, linux-ipc,
byte-stream, idl, python-stream and hosted-development. `inventory.json` preserves
all archive entries including shared-library symlink targets and every manifest.
The Linux archive includes the static C99 API archive and versioned `.so.2.0.0`
with `.so.2`/`.so` links. Python and IDL archives contain architecture-independent
source. Python native I/O qualification remains Linux-only; hosted-development
explicitly does not qualify native macOS/Windows.

`run*.log.gz` and `extra-consumers.log.gz` are lossless complete output including
warnings/errors. `run*-SHA256SUMS`, `provenance.json` and `comparison.json` preserve
output hashes and repeatability results. `SHA256SUMS` checks the evidence bundle.
The actual SDK/source archives remain under the two named `/tmp` directories;
they are not duplicated in Git. Their full hashes and exact source commit are
preserved. Repeatability means this compiler/toolchain/native environment, not
arbitrary compilers or platforms.

Native socket/process tests ran outside the sandbox. No long-duration stress run,
physical hardware, benchmark rerun, tag, push, release dispatch or publication
formed part of this task. Passing these checks does not authorize a release or
replace the independent release eligibility gates.

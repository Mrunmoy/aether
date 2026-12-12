# Current regression results

The preserved baseline `5d088f0` passed `python3 build.py -t` with a fresh
isolated build directory: 30 CTests, 139 generator tests and 16 stream tests.
The initial sandbox invocation failed four native IPC tests with EPERM; the
host-permission retry passed. Both outputs are retained.

The canonical host operations debug, release, clang, sanitizers, consume,
noalloc, examples, ipc, native, hosted, byte-stream and tsan all passed from an
isolated archive of `5d088f0`. This does not rerun its completed standalone
physical endurance. `matrix.json` contains elapsed times and exit statuses.

The format operation needs Git metadata and failed in the archive. A separate
read-only invocation in the preserved Git worktree reported existing formatting
violations in H743 qualification sources. `format-worktree.log` retains them.
The full canonical matrix therefore does not have an unconditional PASS.
No macOS or Windows execution is claimed by this Linux run.

Freshly extracted, publisher-checksum-verified Aether v0.1.0 SDKs passed their
installed consumer checks: core, C99 lite, shared memory, shared-memory sender,
Linux IPC, Linux service, hosted C, byte stream, hosted IPC, generated contracts,
and Python stream. Both C and C++ consumers linked against each of the five ARM
SDKs; the two Cortex-M0 consumers also executed in QEMU. Cross-linking is not
physical execution. Exact commands and hashes are retained in `installed-*`.
The first Python invocation used the wrong working directory and failed import;
the corrected invocation and all remaining commands passed. That failed attempt
is preserved, not counted as a package defect. All 63 distinct commands passed.

These regression results are distinct from physical USB/DMA, actual Raspberry Pi
execution, combined RTOS integration and eight-hour campaign acceptance.

The historical Aeolus integration fixture incorrectly required Aether version 2.
Its local CMake requirement now matches published 0.1; both native-poll and Aeolus
modes passed against extracted Aether 0.1.0 and Aeolus 0.1.1 packages. Published
archives remain unchanged. Exact configure/build/run output is in `aether-version-*`.

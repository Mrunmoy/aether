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
That initial format failure is preserved. After the physical campaign closed,
the five inherited and three new fixture files were formatted without changing
the canonical rules. The current worktree format check now passes.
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

The historical Aeolus integration fixture targeted a candidate version-2 SDK.
Its current CMake requirement now matches published 0.1; both native-poll and Aeolus
modes passed against extracted Aether 0.1.0 and Aeolus 0.1.1 packages. Published
archives remain unchanged. Exact configure/build/run output is in `aether-version-*`.

The historical runner retains immutable candidate SDK pins and must use fixture
`7cd0d42e6d49ec799fabc8cc226cd66cb72ffef6`, as documented in its README.
The current published-package checks are separate from that historical replay.

## Post-campaign formatting validation

`tools/build.sh format`, `git diff --check`, and the profiling format unit test
pass after the eight-file style cleanup. Targeted ARM compilation passed for the
bare-metal smoke, FreeRTOS tasks with/without profiling, the profile implementation
for bare metal/FreeRTOS, and direct ThreadX configuration macros. A broader ThreadX
header probe encountered the retained package's missing optional
`tx_execution_profile.h`; this failed probe is preserved and is not claimed as a
passing full-kernel rebuild. The already qualified final ThreadX firmware remains
unchanged. See supporting archive `b-post-style/RESULT.md` and compile logs.

Isolated post-format native Pi builds and ten-second physical finite sessions
passed with independent accounting/allocation verification: Pi 2B 6,379 requests,
Pi 3B+ 10,134. The frozen endurance executables and sources were preserved and
rehashes confirmed they remained unchanged. These new diagnostic/formatting-derived
binaries do not inherit an eight-hour execution claim. Source-generated snapshots
now document the explicit clang-format 23.1.0 post-generation step; the published
generator itself is unchanged.

# Final physical integration qualification — in progress

This record supplements, and does not replace, standalone qualification retained
at local commit `5d088f0`. Its successful 23,511,804-request physical endurance
campaign is preserved unchanged. No completed combined eight-hour campaign is
claimed by this interim report.

## Published dependencies

Actual downloaded packages are used: Aether v0.1.0 (`9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16`),
Aeolus v0.1.1 (`4c814b9c87195cea27483d6d28d1f1d6dbcb6892`) and Ouroboros v2.0.0
(`a5898f9649e13f479b29794aad7531c5f0e270c9`). Publisher checksum verification,
asset identities and package hashes are retained under `provenance/`.
Target-incompatible binary packages are replaced by builds of their exact
published source archives, with that distinction recorded per fixture.
Dependency repositories and mandatory dependency boundaries remain unchanged.

## Independent Aeolus owner review

Both original findings are resolved within the tested published v0.1.1 contracts.
Seven unchanged upstream Linux reactor tests pass against its extracted Linux
binary package. Independent write-fault injection additionally checks EINTR
retry, EIO reporting and short-write reporting. See `aeolus_review/README.md`.

## Canonical regressions and installed packages

The native suite passes 30 CTests, 139 generator tests and 16 Python stream tests.
Twelve additional canonical host operations passed, including Clang, sanitizers,
allocation checks and TSan. All 63 distinct installed-package commands passed,
including five ARM archive profiles and two Cortex-M0 QEMU consumers.
Existing standalone H743 fixture formatting violations remain a separate failing
canonical check. Initial environment and runner failures are preserved under
`regression/`; see its README for exact scope and limitations.

## Physical workstreams

Final frozen-fixture results, independent verification, endurance duration,
measurements and hardware relinquishment are pending. Development preflights
must not be substituted for final acceptance. The fixtures distinguish physical
native USB, physical DMA, actual RTOS execution, Linux native IPC, and
application-provided SSH byte carriers. Host-mediated communication is not a
direct physical MCU-to-MCU link.

Only allocated H743-A, H743-B, Pi2B and Pi3B+ may be used by these workstreams.
No push, tag or new release is authorized or performed.

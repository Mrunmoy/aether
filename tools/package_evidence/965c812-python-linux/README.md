# Exact-commit Python and Linux SDK qualification

Source commit: `965c812c0363d53cf61514cdcce058a396574d54`.
The packaging script used the identical committed blob
`830baff8d3c2efe4c31dfb2b2b7cd5014918c845`. Ongoing working-tree edits were
excluded by `git archive` extraction; every library, generator and consumer was
built from that immutable snapshot.

Two finite local native Linux runs used:

```
AETHER_PACKAGE_SDKS=python,linux python3 tools/release_gate.py package \
  --sha 965c812c0363d53cf61514cdcce058a396574d54 \
  --out /tmp/aether-sdk-965c812-python-linux-run1
AETHER_PACKAGE_SDKS=python,linux python3 tools/release_gate.py package \
  --sha 965c812c0363d53cf61514cdcce058a396574d54 \
  --out /tmp/aether-sdk-965c812-python-linux-run2
```

The tests ran outside the sandbox to permit native socket/process IPC. No
publication, network dispatch, release eligibility override or hardware execution
was performed. This is local package qualification, not release authorization.

Each run builds/tests temporary core, lite and IDL dependencies, then emits only
Linux and Python SDK archives plus the exact source archive. Temporary dependency
SDKs do not enter the Python archive. Native tests pass: core 12, lite 3, aggregate
Linux 21. Generator pytest passes 139 tests. Extracted consumers execute core,
lite, shared sender, native IPC, multi-client service, pure-C99 hosted API,
C++/C99/Python negotiated contracts, and all 16 stream tests against the extracted
Python module and CLI. The C99 hosted consumer uses a C++ final linker/runtime.

`run*.log.gz` contain losslessly compressed complete build/test/install/consumer
output. `inventory.json` records both installed SDK file inventories and manifests.
`provenance.json` records source and compiler identities. `run*-SHA256SUMS` are the
packaging outputs; `comparison.json` records repeat-run byte comparisons.
`SHA256SUMS` protects this evidence bundle. Binary/source archives remain in the
named `/tmp` output directories and are not duplicated here; their hashes are
preserved, and their source commit is retained in Git.

The Python archive is architecture-independent source but currently qualified
only on Linux socketpair/PTY execution. Physical UART, native Windows/macOS,
embedded timing, and hard-real-time behavior are not implied. Repeatability is
for this compiler/toolchain/environment, not across arbitrary toolchain versions.

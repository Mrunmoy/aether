# IDL 2.0 retirement evidence

These raw logs were captured while validating the edits subsequently committed as
`5ffed65e4ecb896fd228e6f52265c5a380c2d6b0`. They are working-tree qualification of
that change, not a frozen exact-archive package run. Paths in logs name temporary
build directories; those paths are not required to inspect this evidence.

Collection before: 413 tests. Collection after: 155 tests, all passing. Removed:
224 obsolete emitter/hash tests and 36 old receiver-thread runtime tests. Added:
two portable CLI policy tests. Portable/parser/lexer/stream coverage was retained.

Commands:

```
PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test tools/aether_ipc/test tools/aether_stream/tests --collect-only -q
PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test tools/aether_stream/tests --collect-only -q
PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test tools/aether_stream/tests -q --tb=short
python3 tools/ipcgen/test/run_core_baremetal.py --build-dir /tmp/aether-idl-retirement-m0
cmake -S tools/ipcgen -B /tmp/aether-idl-retirement-install-build -DCMAKE_INSTALL_PREFIX=/tmp/aether-idl-retirement-install
cmake --install /tmp/aether-idl-retirement-install-build
python3 /tmp/aether-idl-retirement-install/bin/aether-ipcgen.py tools/ipcgen/test/fixtures/core/sensor.idl --outdir /tmp/aether-idl-retirement-install-generated --service-id 42 --schema-version 3
```

The first collection precedes deletion, so it intentionally names now-removed
files. Cortex-M0 execution used ARM GCC 12.3.Rel1 and QEMU 8.2.7 (microbit machine),
with their binaries supplied on PATH. The test generates C99 service code and
Python golden frames, compiles firmware, and executes the negotiated service
exchange. Its stack sample covers boot/checks plus sampling, excluding reporting.
Emulation is not physical-board qualification. SHA256SUMS covers the raw logs.

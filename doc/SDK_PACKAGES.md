# Independent SDK packages

`tools/release_gate.py package` builds local SDK archives from one exact committed
snapshot. It never publishes, tags, pushes, or dispatches a workflow. Local package
success does not satisfy or bypass the separate release eligibility checks.

```sh
python3 tools/release_gate.py package --sha FULL_40_CHARACTER_COMMIT --out /tmp/aether-sdks
```

The output directory must be empty. The command preserves a `git archive` source
archive and emits separate SDK archives selected by `AETHER_PACKAGE_SDKS`:

| Selection | Archive label | Contents and imported CMake targets |
|---|---|---|
| `core` | `core-wire` | C++20 core plus C99 wire protocol; `aether::core`, `aether::wire` |
| `lite` | `lite-c99` | C99 portable service runtime plus wire; `aether::lite_core`, `aether::wire` |
| `shared` | `shared-memory` | Standalone Linux shared-memory transport, no core/wire dependency; `aether::shared_memory` |
| `linux` | `linux-ipc` | Linux shared-memory/native IPC, bounded multi-client service and hosted C99 API plus core/wire dependencies; `aether::shared_memory`, `aether::linux_ipc`, `aether::linux_service`, `aether::hosted_c`, versioned `aether::hosted_c_shared` |
| `byte` | `byte-stream` | Bounded byte pump and core/wire; Linux also includes serial-device support; `aether::byte_stream` |
| `hosted-dev` | `hosted-development` | Explicit opt-in Linux POSIX development adapter plus core/shared closure; `aether::hosted_ipc`; native macOS/Windows unqualified |
| `idl` | `idl` | Architecture-independent Python generator, launcher and `aether_ipcgen` CMake config |
| `python` | `python-stream` | Architecture-independent caller-driven Python stream adapter and `bin/aether-stream.py` CLI; Python 3.9+ standard library |

Linux defaults to seven: core, lite, shared, linux, byte, IDL and Python stream.
The hosted-development SDK is never selected by default. Other hosts default to core, lite and IDL; requesting
shared-memory, native Linux, hosted-development or Python stream packaging on another host fails explicitly.
The Python source archive is architecture independent, but its package qualification
currently requires native Linux socketpair/PTY execution. Other-host defaults do
not silently omit required Python tests. For example:

```sh
AETHER_PACKAGE_SDKS=core,lite python3 tools/release_gate.py package --sha FULL_SHA --out /tmp/embedded-sdks
AETHER_PACKAGE_SDKS=idl python3 tools/release_gate.py package --sha FULL_SHA --out /tmp/tooling-sdk
```

Each library SDK is self-contained for its stated targets. Wire/core dependencies
are intentionally included where needed, so recipients can choose one SDK without
reconstructing a dependency graph. Use separate prefixes when combining SDKs;
CMake resolves matching dependencies through `CMAKE_PREFIX_PATH`. The Linux
shared sender is opt-in through `find_package(aether_shared_memory 0.1 CONFIG
REQUIRED COMPONENTS sender)` and its `aether::shared_sender` target. No external
ecosystem, RTOS, USB or other optional dependency is fetched or bundled.
The current tree has no mandatory ecosystem dependency gitlinks; external
dependency contents are not embedded in these SDKs.
Runnable examples and consumer source fixtures are supplied in the accompanying
source archive, not duplicated inside each SDK archive. Build them against the
extracted SDK prefixes as described below and in `examples/portable/README.md`.
The Python stream SDK includes the project licence at `share/aether-stream/LICENSE`.

## Consuming extracted archives

Extract into a fresh prefix and use ordinary imported packages:

```cmake
find_package(aether_core 0.1 CONFIG REQUIRED)
find_package(aether_lite_core 0.1 CONFIG REQUIRED)
target_link_libraries(application PRIVATE aether::core aether::lite_core)
```

Installed tooling runs without the checkout or PYTHONPATH configuration:

```sh
python3 /path/to/idl-prefix/bin/aether-ipcgen.py service.idl --backend core_c \
  --service-id 42 --schema-version 3 --outdir generated
```

Its CMake config exposes `AETHER_IPCGEN_EXECUTABLE` and the command list
`AETHER_IPCGEN_COMMAND` (Python interpreter plus relocatable launcher):

```cmake
find_package(aether_ipcgen 0.1 CONFIG REQUIRED)
execute_process(COMMAND ${AETHER_IPCGEN_COMMAND} "${CMAKE_CURRENT_SOURCE_DIR}/service.idl"
  --backend core_cpp --service-id 42 --schema-version 3 --outdir "${CMAKE_CURRENT_BINARY_DIR}/generated"
  COMMAND_ERROR_IS_FATAL ANY)
```

The tooling SDK requires Python 3.9+ and uses only the standard library at runtime.
The former legacy emitters were removed in 2.0. `core_cpp` is the default; every
backend requires explicit nonzero service/schema identities. Portable `core_cpp`,
`core_c` and `core_python` behavior and limits are documented in `core-idl.md`;
`MIGRATION_IDL_2.md` documents the intentional API and wire break.


The independent Python stream launcher does not require PYTHONPATH:

```sh
python3 /path/to/python-prefix/bin/aether-stream.py --module generated/service_core.py \
  --fd 3 --generation 77 --method read --request '{}' --timeout-ms 5000
```

The descriptor must be explicitly inherited, configured and nonblocking; the CLI
borrows it and performs one negotiated RPC. For imports use
`PYTHONPATH=/path/to/python-prefix/share/aether-stream/python` and
`from aether_stream import StreamClient, FDIO`. Generation still requires the
separate IDL SDK. The adapter has no worker or internal waits; the CLI owns its
selector loop. See [its lifecycle contract](../tools/aether_stream/README.md).

## Qualification and provenance

Packaging requires native C/C++20 tools, CMake/CTest, Python with tar extraction
filters, and pytest when IDL or Python stream is selected. Every selected library is built and its
committed tests executed before installation. Archives are then extracted to new
prefixes. Separate consumers compile/link/run only imported installed targets;
Aether package cache paths are checked to reject resolution outside extracted SDKs.
Core and C99 smoke consumers execute; the standalone shared-memory consumer
links and runs without core/wire in its extracted prefix. Linux additionally runs a shared-channel
sender consumer, independent-process native IPC tests, bounded multi-client service
consumer and pure-C99 hosted API process consumer. The static hosted C99 API
requires a C++ final linker/runtime, documented by its imported target. The
versioned shared C API library (`.so.0.1.0` with `.so.0`/`.so` links on Linux)
also passed an independently extracted process consumer configured with only C;
its implementation still uses C++. Byte-stream packaging
runs the pump, Linux serial/PTY fixtures and extracted consumer; C99 lite is only
a build/test dependency for the PTY fixture and is omitted from the byte archive.
Hosted-development manifests explicitly record development-only status and absent
native macOS/Windows qualification. IDL qualification uses
only the extracted launcher to generate C/C++/Python contracts, then executes the
installed-library C++→C99 and Python→C99 negotiated-service consumers. Selecting
IDL alone builds temporary core/lite SDKs for these tests without distributing
those unrequested archives. Selecting Python stream also builds temporary IDL,
core and lite test dependencies, runs the same installed generated-contract
consumers, and executes the stream adapter tests against the extracted Python
module and launcher with the extracted IDL/lite peers. None of those test-only
dependencies is embedded in the Python archive. Its manifest records Linux-only
execution qualification and no physical UART/native macOS/Windows claim.

Each SDK includes `AETHER_SDK.json` with the full source commit, source archive
SHA-256, version, SDK scope, platform/architecture and CMake-detected compiler
identity/version. Output `provenance.json` describes the selected archives and
qualification scope; `SHA256SUMS` covers all completed output files except itself.
A failed command may leave partial archives, but it does not produce the final
checksum/provenance success set. Do not distribute partial output.

Tar entries are sorted and normalize ownership, permissions and modification times
to the committed source epoch; gzip headers omit filenames and use timestamp zero.
`SOURCE_DATE_EPOCH` is supplied to builds. Archive determinism means identical
committed inputs, compiler/toolchain, build configuration and native environment;
it is not a claim that different compiler versions produce identical libraries.
No wall-clock timestamp or temporary installation path is deliberately embedded
in SDK provenance. Repeat-build checksum comparison is required for final frozen
release packages. Native package tests are not physical-board or RTOS evidence.

## Retained candidate results

Two exact `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551` runs selected all eight SDKs,
including opt-in hosted-development, and reproduced every output byte-for-byte.
Both runs passed the required package tests and extracted consumers; extra checks
ran all four portable examples with blocking convenience ON and OFF and the
C-only shared-library process consumer. Full inventories, shared-library symlink
targets, manifests, checksums and raw logs are in the
[all-eight SDK evidence](../tools/package_evidence/0e9a80a-all/README.md).

The Python archive from that run is superseded by the corrected `e1a86cf`
package, which includes the missing project licence. Two exact-source runs
passed extracted tests and reproduced all outputs; see the
[corrected Python evidence](../tools/package_evidence/e1a86cf-python/README.md).
The [candidate inventory](../docs/CANDIDATE_PACKAGES.json) identifies all 13
selected SDKs with actual build revisions and hashes, excluding the old Python archive.

The implementation is frozen at `4837ebb22b55e2f71282a32a65f57d23179eef22`.
[Recorded blob comparison](../qualification/evidence/0e9a80a-native/README.md)
establishes unchanged runtime/build inputs through that revision; the native
package runs keep their actual `0e9a80a` provenance. Separately, the corrected
[ARM SDK repeat](../tools/package_consumers/arm/evidence/4837ebb-reproducible/RESULT.md)
built all five profiles twice at `4837ebb`, with byte-identical archives, 20
installed C99/C++ consumers and four M0 QEMU executions. Other ARM profiles remain
compile/link-only. All [five eight-hour campaigns](../qualification/evidence/4837ebb-endurance/README.md)
passed separately. Native macOS/Windows execution, physical timing and final
installed Aeolus/Ouroboros integration are not qualified by these package results.
Publication requires separate owner authorization.

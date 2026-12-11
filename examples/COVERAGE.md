# Example execution coverage

Commands below are entry points, not claims that every command was run at every
revision. The linked evidence records exact commands, environment, source hashes
and results. `0e9a80a` means
`0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`; frozen runtime `4837ebb` means
`4837ebb22b55e2f71282a32a65f57d23179eef22`. Recorded runtime/build blob comparison
establishes equivalence between those revisions; it does not relabel earlier
executions. SDK archives contain installed libraries/tooling and documentation;
example source is supplied in the accompanying exact-commit source archive.

| Requested use | Public example or fixture | Entry point | Recorded execution |
|---|---|---|---|
| Minimal direct communication, bounded messages and coalesced readiness | [Portable examples](portable/README.md) | `tools/build.sh examples` | Four extracted-package programs, `0e9a80a`, Linux; [SDK evidence](../tools/package_evidence/0e9a80a-all/README.md) |
| Asynchronous RPC, optional synchronous RPC, cancellation and timeout | Portable RPC example; [blocking contract](../core/BLOCKING.md) | `tools/build.sh examples`; `tools/build.sh noalloc` | All four portable programs with blocking convenience ON and OFF; allocation-intercepted core tests at `0e9a80a` |
| Publish/subscribe, subscriber backpressure, descriptors and multiple leases | Portable ownership example; [DAQ model](../core/examples/daq/README.md) | `tools/build.sh examples` | Extracted example and native core model at `0e9a80a`; partial delivery and reclamation accounting |
| Real shared-memory processes and caller-driven progress | [Native IPC](../transports/linux_ipc/README.md), [multi-client services](../transports/linux_service/README.md) | `tools/build.sh native` | Native fork/exec, reconnection and extracted SDK consumers at `0e9a80a`; [native evidence](../qualification/evidence/0e9a80a-native/README.md) |
| Peer termination, endpoint recovery and shared leases | [Process campaigns](../qualification/processes/README.md) | `tools/build.sh soak lifecycle 10 COMMIT` | [Eight-hour `4837ebb` pass](../qualification/evidence/4837ebb-endurance/lifecycle/REPORT.md): 28,759 peer generations and balanced resource/lease recovery |
| Continuous DAQ and independent typed services | [Five-process DAQ](../qualification/daq/README.md) | `tools/build.sh daq 8 COMMIT` | [Eight-hour `4837ebb` pass](../qualification/evidence/4837ebb-endurance/daq/REPORT.md): 1,152,000 blocks reclaimed, typed RPC and independent storage backpressure |
| Serial and USB-style injected transport | [Byte-stream/PTY fixtures](../transports/byte_stream/README.md) | `tools/build.sh byte-stream` | Linux PTY with C99 peer, partial I/O, notifications and saturation at `0e9a80a`; no physical UART/USB device execution |
| Bare-metal C++ | [ARM SDK consumers](../doc/ARM_SDK.md) | `tools/build.sh package-arm --revision COMMIT --output NEW_DIRECTORY` | Two repeated `4837ebb` package builds; C++ and C99 M0 consumers run in QEMU; M0+/M4/M7/A9 compile/link only |
| C99 firmware and generated host interoperability | [Portable IDL guide](../doc/core-idl.md), generated bare-metal fixture | `python3 tools/ipcgen/test/run_core_baremetal.py` | Actual M0 QEMU, Python-generated negotiation/float/text vectors at `0e9a80a`; [embedded evidence](../qualification/evidence/0e9a80a-embedded/RESULT.md) |
| FreeRTOS | [Native-kernel fixture](../integrations/freertos/README.md) | `tools/build.sh freertos` | Pinned kernel, Cortex-M3 QEMU at `0e9a80a`; task notifications, RPC, subscriptions, queue exhaustion and lease recovery |
| ThreadX | [Native-kernel fixture](../integrations/threadx/README.md) | `tools/build.sh threadx` | Pinned Linux simulator at `0e9a80a`; native semaphore/timer/task paths; quiescent task deletion only |
| Zephyr | [Native-kernel fixture](../integrations/zephyr/README.md) | `tools/build.sh zephyr` | Pinned kernel, Cortex-M3 QEMU at `0e9a80a`; native tasks/timer and ownership accounting |
| AArch64 portable execution | Core/C99/model test executables | `tools/build.sh arm64` | 16 tests at `0e9a80a` in QEMU user mode; not native AArch64 process IPC |
| Linux C API | [Hosted C examples](../transports/hosted_c/README.md) | `tools/build.sh native` | Pure-C99 independent processes at `0e9a80a`, static/shared extracted consumers; shared consumer configures only C |
| Python client and CLI | [Python stream examples](../tools/aether_stream/README.md) | `tools/build.sh python` | 16 tests at `0e9a80a`, actual C99 PTY/socketpair and extracted CLI; hosted allocation permitted |
| IDL-generated client/server and cross-language exchange | [Portable generated example](portable/README.md), generator conformance fixtures | `tools/build.sh codegen`; `tools/build.sh examples` | 139 generator tests, C++/C99 and Python/C99 extracted interoperability at `0e9a80a` |
| Elysium communication boundary | [Capability example](../core/examples/elysium/README.md) | `tools/build.sh examples` | Host capability/permission model at `0e9a80a`; no real privilege transition or Elysium kernel linkage |
| Optional execution adaptation | Native RTOS notification/wait fixtures and DAQ caller-driven progress above | Corresponding RTOS and DAQ commands | Actual kernels and native Linux reference adaptation; no Aeolus integration claim |
| macOS and Windows | [Hosted adapter fixture](../transports/hosted_ipc/README.md) | `tools/build.sh hosted` on the target OS, explicit unqualified-platform opt-in | Native execution unavailable. Linux POSIX tests and retained MinGW/Wine compatibility checks do not qualify these native platforms |
| Independent installed packages | [SDK consumers](../doc/SDK_PACKAGES.md) | `tools/release.sh package --sha COMMIT --out NEW_DIRECTORY` | Eight selections repeated at `0e9a80a`; five corrected ARM profiles repeated at `4837ebb` |
| Actual Aeolus/Ouroboros integration | [Integrated acceptance contract](../docs/INTEGRATED_ACCEPTANCE.md), [Aeolus package fixture](../qualification/integration/aeolus/README.md) | Fixture runner with exact committed source and extracted SDK paths | [Six actual Aeolus/standalone runs passed](../qualification/integration/aeolus/evidence/RESULT.md); Ouroboros/all-three not executed or accepted |

All [five endurance campaigns](../qualification/evidence/4837ebb-endurance/README.md)
have complete verified duration and terminal reports. Short examples, unit tests,
emulator execution and finite benchmarks do not independently establish endurance
or final integrated release acceptance.

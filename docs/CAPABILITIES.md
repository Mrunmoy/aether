# Frozen candidate capability and evidence matrix

> v0.1.0 publication update: finite native macOS 15 and Windows Server 2022
> hosted CI execution is now available. Historical qualification limits below
> retain their original scope; see [release scope](RELEASE_v0.1.0.md) for the
> current distinction between hosted CI, endurance and physical hardware.


The implementation is frozen at `4837ebb22b55e2f71282a32a65f57d23179eef22`.
This matrix records completed independent qualification, including all five
eight-hour campaigns, and its limits. It does not declare final integrated release acceptance. See the
[freeze record](../qualification/FREEZE.md).

| Component | Implemented behavior | Execution evidence / limits |
|---|---|---|
| Bounded local channels | Caller slots, copied inline messages, rejection, drain/close, generations | GCC/Clang host tests, allocation interception; caller-serialized |
| Endpoints | Bounded registration, platform authorization, coalesced native readiness | Host models and actual RTOS callbacks; no MPU/MMU enforcement |
| Asynchronous RPC | Bounded retained completions, direct sender injection, cancellation, deadlines, late/duplicate rejection | Host tests and independent Linux processes; cancellation does not cancel remote execution |
| Shared-buffer ledger | Read-only leases, exclusive transfer, quiescent borrower retirement and reclaim retry | Exact model/RTOS accounting; mapping and device revocation remain platform-owned |
| Subscriptions | Independent per-subscriber queues, explicit partial fan-out, cleanup | Native five-process DAQ with repeated storage stalls and exact lease/RPC accounting; final integrated endurance pending |
| Wire/parser | Shared C99 implementation, explicit LE/CRC, bounded incremental parser | C/C++ golden vectors and bounded negotiation; 100,000 wire-codec fuzz iterations plus parser recovery tests; eight-hour incremental-parser campaign passed with exact frame/byte accounting |
| Native Linux IPC | Resumable connection, authenticated local peer policy, batched native wakes, cleanup/reconnect | Real fork+exec clients, 2000 batched RPCs, killed peers, FD/thread census and sanitizers |
| Multi-client Linux services | Caller-owned slots, bounded dispatch, retained replies, per-peer partial broadcast and stop/drain | Native multiple processes, sanitizers and extracted installed consumer; no receiver thread |
| Byte streams and serial | Injected bounded pump, bidirectional notifications, Linux termios device adapter | Real PTY/C99 exchanges, saturation, partial I/O and sanitizers; no physical USB qualification |
| macOS/Windows hosted adapters | Native socket/mapping and named-pipe/event implementations with explicit opt-in | Linux POSIX surrogate and MinGW/Wine compatibility passed; native target execution remains pending |
| Elysium-style boundary | Capability-scoped injected publication with generation checks | Executable host contract fixture; no Elysium kernel or privilege transition executed |
| Shared-memory transport | Pointer-free SPSC layout, configurable capacity, atomic complete publication | Real Linux processes at different addresses; same-ABI compliant peers only |
| Bare metal | Freestanding channel/wire and generated C99 service firmware | Cortex-M0 QEMU with host-produced negotiated vectors and measured stack sentinel; M0/M0+/M4/M7/A9 cross builds; no physical timing claim |
| Portable IDL | Bounded C++20/C99/Python codecs, async clients, handlers, notifications and topic records | Actual generated cross-language exchanges and 139 current generator tests; bounded UTF-8 and IEEE754 floats; documented payload limits |
| AArch64 | Core, C99 service and bounded state-model executable builds | 16/16 QEMU user-mode tests; not native AArch64 IPC or physical timing |
| Optional blocking RPC | Explicit permission/deadline/progress hooks, recursive rejection and retained completion | Deterministic tracker tests and allocation/sanitizer checks; platform owns wait policy |
| FreeRTOS | Native tasks, notifications, RPC, subscriptions and ownership | Actual Cortex-M3 kernel in QEMU; no application-ISR or arbitrary task-death claim |
| ThreadX | Native tasks, semaphore wakeups, timer, RPC and ownership | Actual Linux simulator; only quiescent C++ task deletion qualified |
| Zephyr | Native tasks, wakeups, timer, RPC and ownership | Cortex-M3 QEMU fixture; see integration evidence for exact revision and runner status |
| Installed SDKs | Namespaced targets and independently consumable headers/libraries | Seven default Linux SDK variants and opt-in hosted-development SDK; extracted consumers and recorded byte-identical repeated builds |
| Hosted C API | Queried caller placement storage, async RPC, raw notifications and explicit native progress | Pure-C99 process sources, sanitizers and extracted static/shared consumers; versioned shared-library consumer configures only C; static target requires a C++ final linker |
| Python stream adapter | Bounded partial I/O, selector readiness, explicit deadlines/reconnect and CLI | 16 tests with real C99 PTY/socketpair and installed CLI; Python heap allocation is permitted |
| ARM SDK profiles | Core/wire/C99 lite for M0/M0+/M4/M7/A9 | Two exact frozen builds: 20 extracted C/C++ compile/link consumers, four M0 QEMU executions, five byte-identical SDK archives; other profiles compile/link only |
| Aeolus | Optional installed executor/native readiness integration; no deferred-work queue | Six finite comparison runs passed with real IPC, one thread/process, one-shot deadlines and idle/wake accounting; owner provenance/failure-path review remains open |
| Ouroboros | Bounded-buffer integration remains optional | Qualified replacement package and all-three acceptance pending |

The obsolete runtime, receiver-thread Python implementation, generator backends,
mandatory dependency gitlinks and old application examples have been retired from
the current tree. Git history and attribution are preserved. [Runtime migration](../doc/MIGRATION_RUNTIME_2.md)
and [IDL migration](../doc/MIGRATION_IDL_2.md) describe the incompatible API/wire
transition and intentional test-inventory changes. Historical platform evidence
does not qualify a replacement adapter.

Retained [native qualification](../qualification/evidence/0e9a80a-native/README.md)
at `0e9a80a` passed 30/30 GCC and sanitizer CTests, 139 generator tests, 16 Python
stream tests, allocation checks and 14/14 TSan tests. Its recorded runtime/build
blob comparison establishes unchanged inputs through the frozen revision;
results retain their original tested source identity.
[Embedded evidence](../qualification/evidence/0e9a80a-embedded/RESULT.md),
[all eight native/language SDK selections](../tools/package_evidence/0e9a80a-all/README.md)
and the [corrected ARM repeat](../tools/package_consumers/arm/evidence/4837ebb-reproducible/RESULT.md)
retain exact source, tool and artifact hashes. Finite
[host IPC](../benchmarks/ipc/evidence/final-4837ebb-summary.md) and
[ThreadX simulator](../benchmarks/rtos/evidence/frozen-4837ebb/README.md)
measurements are complete within their stated scope.

All [five eight-hour campaigns](../qualification/evidence/4837ebb-endurance/README.md)
passed against the frozen revision, with verified duration, integrity, ownership
and cleanup accounting. Interrupted attempts contribute no accepted time.
Native macOS/Windows execution, physical
timing and qualified installed Aeolus/Ouroboros integration remain unestablished.
Publication remains separately owner-authorized.

The [actual Aeolus package fixture](../qualification/integration/aeolus/evidence/RESULT.md)
establishes its stated finite integration scope, not all-three acceptance or
unexecuted dependency failure paths. Its standalone comparison shares the same
executable and clock helper; independently dependency-free operation is established
by the separate core/native SDK and endurance evidence.

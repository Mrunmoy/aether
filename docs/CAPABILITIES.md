# Development capability and evidence matrix

This describes the current development branch. It does not declare release
acceptance, feature freeze or completed endurance qualification.

| Component | Implemented behavior | Execution evidence / limits |
|---|---|---|
| Bounded local channels | Caller slots, copied inline messages, rejection, drain/close, generations | GCC/Clang host tests, allocation interception; caller-serialized |
| Endpoints | Bounded registration, platform authorization, coalesced native readiness | Host models and actual RTOS callbacks; no MPU/MMU enforcement |
| Asynchronous RPC | Bounded retained completions, direct sender injection, cancellation, deadlines, late/duplicate rejection | Host tests and independent Linux processes; cancellation does not cancel remote execution |
| Shared-buffer ledger | Read-only leases, exclusive transfer, quiescent borrower retirement and reclaim retry | Exact model/RTOS accounting; mapping and device revocation remain platform-owned |
| Subscriptions | Independent per-subscriber queues, explicit partial fan-out, cleanup | Native five-process DAQ with repeated storage stalls and exact lease/RPC accounting; final integrated endurance pending |
| Wire/parser | Shared C99 implementation, explicit LE/CRC, bounded incremental parser | C/C++ golden vectors, bounded version/payload negotiation, persistent-context fuzz and recovery samples |
| Native Linux IPC | Resumable connection, authenticated local peer policy, batched native wakes, cleanup/reconnect | Real fork+exec clients, 2000 batched RPCs, killed peers, FD/thread census and sanitizers |
| Multi-client Linux services | Caller-owned slots, bounded dispatch, retained replies, per-peer partial broadcast and stop/drain | Native multiple processes, sanitizers and extracted installed consumer; no receiver thread |
| Byte streams and serial | Injected bounded pump, bidirectional notifications, Linux termios device adapter | Real PTY/C99 exchanges, saturation, partial I/O and sanitizers; no physical USB qualification |
| macOS/Windows hosted adapters | Native socket/mapping and named-pipe/event implementations with explicit opt-in | Linux POSIX surrogate and MinGW/Wine compatibility passed; native target execution remains pending |
| Elysium-style boundary | Capability-scoped injected publication with generation checks | Executable host contract fixture; no Elysium kernel or privilege transition executed |
| Shared-memory transport | Pointer-free SPSC layout, configurable capacity, atomic complete publication | Real Linux processes at different addresses; same-ABI compliant peers only |
| Bare metal | Freestanding channel/wire and generated C99 service firmware | Cortex-M0 QEMU with host-produced negotiated vectors and measured stack sentinel; M0/M0+/M4/M7/A9 cross builds; no physical timing claim |
| Portable IDL | Bounded C++20/C99/Python codecs, async clients, handlers, notifications and topic records | Actual generated cross-language exchanges and 139 current generator tests; bounded UTF-8 and IEEE754 floats; documented payload limits |
| AArch64 | Core, C99 service and DAQ model executable builds | QEMU user-mode tests; not native AArch64 IPC or physical timing |
| Optional blocking RPC | Explicit permission/deadline/progress hooks, recursive rejection and retained completion | Deterministic tracker tests and allocation/sanitizer checks; platform owns wait policy |
| FreeRTOS | Native tasks, notifications, RPC, subscriptions and ownership | Actual Cortex-M3 kernel in QEMU; no application-ISR or arbitrary task-death claim |
| ThreadX | Native tasks, semaphore wakeups, timer, RPC and ownership | Actual Linux simulator; only quiescent C++ task deletion qualified |
| Zephyr | Native tasks, wakeups, timer, RPC and ownership | Cortex-M3 QEMU fixture; see integration evidence for exact revision and runner status |
| Installed SDKs | Namespaced targets and independently consumable headers/libraries | Seven default Linux SDK variants and opt-in hosted-development SDK; extracted consumers and recorded byte-identical repeated builds |
| Hosted C API | Queried caller placement storage, async RPC, raw notifications and explicit native progress | Pure-C99 fork/exec sources, sanitizers and extracted package consumers on Linux; implementation links C++ |
| Python stream adapter | Bounded partial I/O, selector readiness, explicit deadlines/reconnect and CLI | 16 tests with real C99 PTY/socketpair and installed CLI; Python heap allocation is permitted |
| ARM SDK profiles | Core/wire/C99 lite for M0/M0+/M4/M7/A9 | Ten extracted C/C++ compile/link consumers; both M0 consumers execute in QEMU; other profiles compile/link only |
| Aeolus / Ouroboros | Integration boundary remains optional | Installed qualified-package integration not yet performed |

The obsolete runtime, receiver-thread Python implementation, generator backends,
mandatory dependency gitlinks and old application examples have been retired from
the current tree. Git history and attribution are preserved. [Runtime migration](../doc/MIGRATION_RUNTIME_2.md)
and [IDL migration](../doc/MIGRATION_IDL_2.md) describe the incompatible API/wire
transition and intentional test-inventory changes. Historical platform evidence
does not qualify a replacement adapter.

Final qualification still requires review closure and feature freeze, final
target/platform and performance reruns, five
continuous eight-hour campaigns and the installed Aeolus/Ouroboros integrated
DAQ workload. Publication remains separately owner-authorized.

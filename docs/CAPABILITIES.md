# Development capability and evidence matrix

This describes the current development branch. It does not declare release
acceptance, feature freeze or completed endurance qualification.

| Component | Implemented behavior | Execution evidence / limits |
|---|---|---|
| Bounded local channels | Caller slots, copied inline messages, rejection, drain/close, generations | GCC/Clang host tests, allocation interception; caller-serialized |
| Endpoints | Bounded registration, platform authorization, coalesced native readiness | Host models and actual RTOS callbacks; no MPU/MMU enforcement |
| Asynchronous RPC | Bounded retained completions, direct sender injection, cancellation, deadlines, late/duplicate rejection | Host tests and independent Linux processes; cancellation does not cancel remote execution |
| Shared-buffer ledger | Read-only leases, producer release, deferred reclamation and retry | Exact model/RTOS accounting; mapping and device revocation remain platform-owned |
| Subscriptions | Independent per-subscriber queues, explicit partial fan-out, cleanup | DAQ model with repeated storage stalls; not yet the final multiprocess DAQ integration |
| Wire/parser | Shared C99 implementation, explicit LE/CRC, bounded incremental parser | C/C++ vectors, interleaved contexts, fuzz sample; version rejection is not negotiation |
| Shared-memory transport | Pointer-free SPSC layout, configurable capacity, atomic complete publication | Real Linux processes at different addresses; same-ABI compliant peers only |
| Bare metal | Freestanding channel/wire firmware | Cortex-M0 QEMU execution; M0/M0+/M4/M7/A9 cross builds; no physical timing claim |
| FreeRTOS | Native tasks, notifications, RPC, subscriptions and ownership | Actual Cortex-M3 kernel in QEMU; no application-ISR or arbitrary task-death claim |
| ThreadX | Native tasks, semaphore wakeups, timer, RPC and ownership | Actual Linux simulator; only quiescent C++ task deletion qualified |
| Zephyr | Native tasks, wakeups, timer, RPC and ownership | Cortex-M3 QEMU fixture; see integration evidence for exact revision and runner status |
| Installed core package | Namespaced targets and independently consumable headers/libraries | Archive/extract/relocate consumer check; not the final SDK inventory |
| Aeolus / Ouroboros | Integration boundary remains optional | Installed qualified-package integration not yet performed |

The hosted C/C++/Python APIs, legacy serial framing and C99 dispatcher remain
available during migration. Their presence does not establish interoperability
with the new envelope. The portable IDL backend and C99 context migration are in
development. Linux/macOS/Windows legacy support is not a claim that every new
transport has been executed on those platforms.

Final qualification still requires full transport/runtime migration, negotiated
cross-language services, target/platform coverage, performance coverage, five
continuous eight-hour campaigns and the installed Aeolus/Ouroboros integrated
DAQ workload. Publication remains separately owner-authorized.

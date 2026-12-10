# Existing ecosystem boundaries

Aether supplies communication semantics; the caller supplies execution and privileged
mechanisms. The interfaces below already exist. Their reference fixtures exercise
actual public APIs without a mandatory ecosystem dependency, receiver thread,
second executor or additional payload staging queue. This mapping does not claim
qualification against Aeolus, Ouroboros, Mnemosyne, Chronos, Iris, Hephaestus or Clio.

| Boundary | Existing interface and ownership | Executed reference / future integration owner |
|---|---|---|
| Transport buffers | [`message_sender`](../core/include/aether/core/sender.hpp) publishes a complete message; [`publication_queue`](../core/include/aether/core/pubsub.hpp) exposes bounded descriptor queue operations. The implementation owns its queue and publication synchronization. | [Shared-memory sender](../transports/shared_memory/include/aether/transports/shared_sender.hpp), native IPC and [DAQ fixture](../qualification/daq/main.cpp). Future Ouroboros integration must preserve complete publication, capacity and rejection without inserting a staging queue. |
| Shared-buffer ownership | [`ownership_platform`](../core/include/aether/core/ownership.hpp) authorizes operations and reclaims resources; descriptors and leases remain pointer-free contracts. Mapping, revocation and device quiescence belong to the platform. | [Terminated-borrower process fixture](../transports/shared_memory/tests/terminated_borrower_test.cpp), DAQ and RTOS ownership callbacks. Future Mnemosyne/Elysium mechanisms supply actual resource permissions and lifetime enforcement. |
| Readiness | [`endpoint_platform`](../core/include/aether/core/endpoints.hpp) injects authorization and payload-free native notification. Failed notification retains readiness; acknowledgment and wait arming follow the [serialization contract](../core/ENDPOINTS.md). | [ThreadX](../integrations/threadx/main.cpp), [FreeRTOS](../integrations/freertos/main.cpp) and [Zephyr](../integrations/zephyr/src/main.cpp) map callbacks onto native semaphore/task wakeups. Future Elysium/Hephaestus supply privileged notification mechanisms. |
| Handler execution | [Generated server bindings](../doc/core-idl.md) decode and dispatch through caller-owned handlers; communication does not select a scheduler. | RTOS server tasks wait, acknowledge, drain and execute requests. DAQ child processes use native polling and generated service dispatch. These are reference execution adaptations; a future Aeolus adapter can call the same progress/dispatch paths from its own execution context. |
| Monotonic time | [`rpc_tracker::expire`](../core/include/aether/core/rpc.hpp) accepts caller ticks; native connection progress takes an absolute time. Aether neither reads an implicit core clock nor synchronizes clocks. | ThreadX `TX_TIMER`/`tx_time_get`, FreeRTOS ticks and Zephyr timer fixtures drive deadlines. DAQ uses hosted monotonic time. Future Chronos supplies time through the same boundary. |
| Waiting | [`blocking_driver`](../core/include/aether/adapters/blocking_rpc.hpp) injects permission to block, time and one bounded wait/progress step. Async operations require no wait adapter. | [Blocking tests](../core/tests/blocking_test.cpp) exercise deadlock rejection and completion. RTOS fixtures use native waits; DAQ uses `poll`. Future Aeolus/Elysium retain ownership of scheduling and wakeup policy. |
| Diagnostics | Explicit operation results, per-subscriber delivery results and [`ownership_ledger::counts`](../core/include/aether/core/ownership.hpp) expose accounting. The caller chooses reporting policy; no logging service is embedded. | DAQ checks exact delivery/RPC/lease totals and writes terminal reports; RTOS fixtures assert reclamation and wake counts. Optional Clio integration may consume these outcomes without becoming a core dependency. |
| Discovery/registration | [`endpoint_registry`](../core/include/aether/core/endpoints.hpp) registers bounded identities. [`ipc_listener` / `ipc_connection`](../transports/linux_ipc/include/aether/transports/linux_ipc.hpp) provide explicit native name establishment; [`capability_binding`](../core/examples/elysium/main.cpp) injects a platform-resolved sender. | [Native process tests](../transports/linux_ipc/tests/linux_ipc_test.cpp) exercise named connection establishment; the Elysium host fixture exercises capability-scoped binding and revocation. Platform/Elysium discovery supplies the binding; no distributed discovery or global service registry is implied. |
| Byte-stream I/O | [Injected byte pump](../transports/byte_stream/include/aether/transports/byte_stream.hpp) borrows read/write callbacks and caller storage, preserving partial progress and backpressure. | [PTY/C99 fixture](../transports/byte_stream/tests/pty_test.cpp) exercises real hosted byte I/O. Future Iris or Hephaestus drivers supply USB/UART bytes; no controller implementation or physical-device qualification is implied. |

## Evidence and limits

The [native evidence](../qualification/evidence/0e9a80a-native/README.md) records
exact source, commands and raw logs for host models and real Linux processes.
The [embedded evidence](../qualification/evidence/0e9a80a-embedded/RESULT.md) and
individual [ThreadX](../integrations/threadx/README.md),
[FreeRTOS](../integrations/freertos/README.md) and
[Zephyr](../integrations/zephyr/README.md) records distinguish simulator/emulator
execution from physical hardware. The [DAQ contract](../qualification/daq/README.md)
and [finite preflight evidence](../qualification/evidence/0e9a80a-preflight/README.md)
establish their recorded workload scope; ongoing endurance requires its own
terminal duration and accounting evidence.

A native callback/task/poll fixture is a tested reference adaptation, not proof
that an external executor or buffer package integrates correctly. Actual installed
Aeolus/Ouroboros execution remains governed by [integrated acceptance](INTEGRATED_ACCEPTANCE.md).
Callbacks must retain the documented lifetime, serialization and bounded-work
contracts. Host authorization fixtures do not implement MPU/MMU protection or
prove device revocation. No additional discovery, diagnostic or execution API is
introduced by this documentation.

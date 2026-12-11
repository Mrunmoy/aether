# Aether examples

The [execution coverage matrix](COVERAGE.md) maps each example category to its
entry point, tested revision, retained evidence and qualification limits.

[Portable installed-package examples](portable/README.md) demonstrate bounded
messages/readiness, asynchronous and optional blocking RPC, cancellation/timeouts,
shared ownership, independent consumer backpressure and generated C++/C99 exchange.
Configure this directory with `CMAKE_PREFIX_PATH` pointing to extracted SDKs.

Other independently executable public-API examples and fixtures:

- [Native Linux services](../transports/linux_service/README.md) and
  [hosted C99 calls](../transports/hosted_c/README.md).
- [Python stream client and CLI](../tools/aether_stream/README.md),
  [serial and injected streams](../transports/byte_stream/README.md).
- [Real-process DAQ](../qualification/daq/README.md) and
  [peer termination/recovery](../qualification/processes/README.md).
- [Bare-metal and ARM SDK consumers](../doc/ARM_SDK.md),
  [FreeRTOS](../integrations/freertos/README.md),
  [ThreadX](../integrations/threadx/README.md),
  [Zephyr](../integrations/zephyr/README.md).
- [Elysium-style boundary](../core/examples/elysium/README.md),
  [macOS/Windows adapter limits](../transports/hosted_ipc/README.md).

Old platform dashboards and generated classes are retained in Git history, not
shipped as runnable 2.x examples. They depend on the retired ABI and must be ported
using [the runtime migration guide](../doc/MIGRATION_RUNTIME_2.md). Models, emulator
execution and unavailable native targets are explicitly distinguished in each
example. Qualified Aeolus/Ouroboros execution remains a separate acceptance gate.

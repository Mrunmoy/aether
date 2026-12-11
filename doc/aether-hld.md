# Aether high-level design

The current design is documented in the [portable architecture guide](architecture-guide.md).
It separates caller-owned communication state from execution, authorization,
mapping and device lifetime. No ecosystem library is a mandatory dependency.

Public modules are documented at their implementation boundaries:

- [Channels and complete publication](../core/README.md).
- [Native readiness endpoints](../core/ENDPOINTS.md).
- [Asynchronous RPC and terminal retention](../core/RPC.md).
- [Subscriptions and independent backpressure](../core/PUBSUB.md).
- [Shared-buffer references and reclaim](../core/OWNERSHIP.md).
- [Portable wire protocol](../protocol/README.md).
- [Native Linux transport](../transports/linux_ipc/README.md).
- [Stream/device transport](../transports/byte_stream/README.md).

Execution adapters drive these APIs directly. They must not add unnecessary
payload queues, copies or receiver threads. Structural accounting and measured
comparisons are required by [integrated acceptance](../docs/INTEGRATED_ACCEPTANCE.md).
Historical class-inheritance diagrams are not current API or wire-layout contracts.

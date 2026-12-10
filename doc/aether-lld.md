# Aether low-level design references

The current implementation specifications live beside the code so field widths,
state transitions and error behavior have one maintained definition.

| Boundary | Specification |
|---|---|
| Serialized inline publication | [core channel](../core/README.md) |
| Payload-free readiness and retry | [endpoints](../core/ENDPOINTS.md) |
| Request identity, cancellation, expiry and collection | [RPC](../core/RPC.md) |
| Explicit bounded blocking convenience | [blocking adapter](../core/BLOCKING.md) |
| Resource/lease generations and quiescent recovery | [ownership](../core/OWNERSHIP.md) |
| Partial fan-out and per-subscriber leases | [subscriptions](../core/PUBSUB.md) |
| ATHR header, CRC and negotiation | [wire protocol](../protocol/README.md) |
| Incremental framing and notification backpressure | [stream RPC](../core/STREAM_RPC.md) |
| Interprocess atomic layout | [shared memory](../transports/shared_memory/README.md) |
| Native setup, handle lifetime, batching and liveness | [Linux IPC](../transports/linux_ipc/README.md) |
| Fixed client slots and retained responses | [Linux services](../transports/linux_service/README.md) |
| Typed field encoding and schema compatibility | [portable IDL](core-idl.md) |

Do not infer a wire ABI from a C++ object size or copy a process-local pointer into
a descriptor. Native shared-memory and byte-stream representations are separate
contracts. Legacy native-endian layouts and serial envelopes are incompatible with
the 2.0 runtime. Source history retains the previous design for migration analysis.

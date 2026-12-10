# Portable IDL generator: high-level design

Aether's generator turns one bounded service contract into C++20, C99 or hosted
Python application codecs. The generated bindings connect to explicit runtime
APIs; they do not choose a transport, create a receiver thread, own an event loop
or allocate communication queues. Start with the runnable
[portable temperature example](../examples/portable/README.md) and the
[IDL cookbook](idl-cookbook.md).

## Contract and runtime boundaries

The contract defines field types/capacities and explicit method/event identities.
The CLI supplies a nonzero service ID and schema version. Names determine source
symbols, not routing identities. This keeps routing stable across source renames
and makes compatibility decisions visible in review.

| Output | Runtime integration | Application responsibility |
| --- | --- | --- |
| `core_cpp` (default) | Typed client around `rpc_tracker`; stateless server decode/respond helpers; notification/topic helpers | Drive transport, deadlines and completion collection; execute service work once; retain prepared responses when publication is full |
| `core_c` | C99 records/codecs and registration helpers for `aether_lite_context` | Supply bounded runtime buffers, callbacks, byte I/O and shutdown |
| `core_python` | Standalone checked codecs and explicit wire-session `Client` | Supply I/O/readiness, bounded outstanding-call policy, monotonic ticks and completion collection |

The Python [stream adapter](../tools/aether_stream/README.md) adds caller-driven
nonblocking byte progress without a receiver thread. Python remains a hosted,
allocating language; C/C++ storage guarantees do not imply Python hard real-time
behavior. The optional C++ `blocking_rpc` adapter sits above asynchronous RPC and
requires a caller-provided deadline-bounded driver; it is not a second runtime.

## Pipeline

```mermaid
flowchart LR
    IDL[IDL text] --> Tokens[Lexer tokens]
    Tokens --> AST[Portable parser / AST]
    AST --> Schema[Bounds / identities / layout validation]
    Schema --> CPP[C++20 header]
    Schema --> C[C99 header and source]
    Schema --> PY[Python module]
    Schema --> Manifest[Deterministic JSON manifest]
```

Validation finishes before the output directory is created. Emitters build their
outputs in memory before the CLI writes files. Invalid schemas therefore produce
no partial generated contract; filesystem failures during writing are still
ordinary I/O failures, not an atomic multi-file filesystem transaction.

## Bounded portable representation

Supported values include explicit-width integers, booleans, enums, IEEE-754
float32/float64, declared structures, fixed arrays, bounded sequences and bounded
UTF-8 text. Scalar/structure layouts use explicit little-endian fields, never
native struct padding or pointer values. A sequence carries a two-byte count;
`string[N]` carries a two-byte UTF-8 byte count with no terminator.

Every worst-case encoding must fit its declared value/RPC/event budget. Current
standalone values are at most 64 bytes; generated RPC application payloads are
at most 48 request bytes / 44 response bytes, including their six-byte schema and
method prefix. This makes required storage reviewable before deployment. Larger
paths, batches or data blocks need a different contract or shared-buffer data
path; the generator does not silently truncate or add a hidden bulk channel.

Codecs validate before committing caller output. Generated C/C++ values have
fixed storage; Python rejects invalid input through `CodecError`. The
[representation reference](core-idl.md) defines UTF-8 validation, float/NaN
semantics, signed integers, enum validation, prefix encoding and exact versions.

## Transport independence

Generated application payloads can travel through an Aether complete-message
sender. Byte transports use the common wire envelope and explicit framing
adapters. `stream_rpc_bridge` connects a C++ tracker to that envelope; the C99 lite
runtime dispatches decoded requests to registered handlers. Transport negotiation
selects wire limits, while generated schema versions still match exactly.

Shared-buffer publication uses descriptors and explicit leases rather than
copying acquisition payloads into every subscriber queue. Generated topic codecs
do not create mappings, grant access or release leases automatically. Platform
integration must provide those policies and preserve caller-owned lifetimes.

## Installation, verification and evolution

The standalone `aether_ipcgen` CMake package installs a Python launcher and
exports `AETHER_IPCGEN_COMMAND`; consumers can generate code without importing
the repository. `core_cpp` is the CLI default, and every backend requires
`--service-id` and `--schema-version`. The cookbook contains commands verified
against both the current module and a fresh installed generator.

The deterministic manifest records IDs, fields, bounds and encoded sizes. It is
an input to review, not an automatic compatibility oracle. Do not reuse method
IDs for changed meanings. Change the schema version when an existing contract's
shape or semantics change. Source compatibility does not imply wire compatibility.

Generated-code qualification includes native C/C++ execution, Python golden
vectors and actual Cortex-M0 emulation. Each evidence record states its source,
tools and platform scope; it does not establish every target or final integrated
release acceptance. See [low-level design](ipcgen-lld.md),
[portable contracts](core-idl.md) and [migration guidance](MIGRATION_IDL_2.md).

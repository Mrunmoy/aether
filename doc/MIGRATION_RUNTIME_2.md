# Runtime migration to Aether 2

This is an intentional major-version API and protocol transition. Portable
communication uses explicit bounded storage and caller-driven progress. Published
1.x history remains intact; old binaries and generated headers are not compatible
with the new runtime and must not be mixed into a 2.x SDK.

| Previous responsibility | Current boundary |
|---|---|
| Inherited `ClientBase` methods and receiver thread | Generated typed async client + `rpc_tracker`; caller receives and dispatches |
| Inherited `ServiceBase` listener and callbacks | Native connection/listener or bounded `linux_service` with caller-owned slots |
| Implicit thread/event-loop coupling | Caller native readiness/timers; optional independently installed executor adapter |
| Broadcast notification | Explicit contract route and per-client publication result, or descriptor pub/sub |
| Native C entry points owning their heap/context | Caller-owned `aether_host_*` placement storage and explicit lifecycle; see hosted C package |
| Python name-discovery client and receiver thread | Generated client plus nonblocking byte-stream callbacks/borrowed fd adapter |
| Global C99 firmware dispatcher | Independent `aether_lite_context`, supplied RX/TX/response/registration storage |
| Implicit or hashed method identity | Explicit service/schema/method/event identities in portable code generation |
| Serial-device wrapper | Linux `serial_device` + bounded byte pump; other platforms inject their own driver |

The portable generator migration and text/float encoding rules are described in
[IDL migration](MIGRATION_IDL_2.md). Generated C99/Python topic types supply codecs;
applications explicitly route them and manage subscription control. C++ topic
helpers compose the ownership ledger and publisher. Do not infer an automatic
subscription protocol or device discovery from the existence of a type codec.

## Transport and compatibility

Native same-ABI shared lanes and ATHR byte-stream frames are distinct protocols.
Neither is compatible with the old native-endian shared frame or serial envelope.
Regenerate both sides, configure matching stable contract IDs and assign nonzero
session generations. If rolling compatibility is required, design and qualify a
separate translator; no implicit old-wire fallback is supplied.

Native Linux support has direct execution evidence. Hosted macOS/Windows adapter
code remains explicitly opted in pending native execution; Wine/POSIX surrogate
results do not qualify those platforms. The hosted C facade currently targets
Linux; its implementation links C++ while exposing a C99 source API. The firmware
C99 lite SDK is a separate pure-C runtime with no C++ requirement. Python's generic
callback boundary is independent of the OS, but fd/PTY execution evidence is Linux.
No old platform test result transfers automatically to a replacement API.

## Progress and storage

A full queue or pending table is an explicit rejection. Terminal RPC results retain
capacity until collected. A cancelled/expired request may still execute remotely;
retry requires an application idempotency policy. Service handlers execute once
per consumed request; a full outgoing lane retains the prepared response rather
than rerunning side effects. Broadcast acceptance and wake outcomes are separate.

Keep callback contexts, placement storage, mappings and driver objects alive until
all borrowed users stop. Stop sources, drain accepted work, collect terminal RPCs,
release leases after actual access ends, and then close/destroy. Peer death alone
does not quiesce DMA. Generation checks do not substitute for permission checks
or persistence across complete object/process replacement.

Long names/paths and bulk data may exceed the new inline budgets. Use a bounded
page protocol or shared descriptor with explicit ownership; do not silently
truncate fields, grow hidden buffers or claim old-schema compatibility.

## Examples and qualification

The [portable examples](../examples/portable/README.md) cover direct communication,
readiness, async/optional blocking RPC, cancellation/timeouts, independent consumer
backpressure and generated C++/C99 exchange. Native transports, Python streams,
RTOS fixtures and the five-process DAQ have separate executable qualification.
The [capability matrix](../docs/CAPABILITIES.md) identifies which targets actually
ran. Old application-specific dashboards and platform demonstrations should be
ported to these boundaries; their old generated source is not a current SDK test.

Final local qualification and integrated acceptance are separate from publication.
Follow the [installed dependency acceptance contract](../docs/INTEGRATED_ACCEPTANCE.md)
without modifying Aeolus or Ouroboros repositories.

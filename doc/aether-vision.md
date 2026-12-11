# Aether: portable communication infrastructure

Aether provides bounded messaging, asynchronous RPC, subscriptions and explicit
shared-buffer ownership across hosted, embedded and RTOS applications. A small
portable runtime separates communication semantics from platform waiting, native
handles, memory mapping and device access. Applications choose the scheduler and
storage policy; the library does not introduce a receiver thread or hidden
executor to deliver work.

## Design commitments

- Caller-owned storage and explicit capacity make accepted work and backpressure
  visible. Inline control messages and shared acquisition payloads have different
  ownership paths; large payloads are not copied into every subscriber queue.
- Asynchronous submission and terminal completion are the primary RPC model.
  Optional blocking convenience requires an application-provided driver and a
  deadline. Cancellation and timeout cannot undo remote side effects.
- Explicit generations, resource identities, leases and cleanup outcomes prevent
  accidental reuse from masquerading as a live session. Platform callbacks must
  authenticate callers and implement actual mapping/access transitions.
- Stable wire fields use explicit widths and byte order. A generated contract
  carries assigned service/method/event IDs and an exact schema version, rather
  than relying on native ABI layout or generated name hashes.
- Transport integration is caller-driven and resumable. Queue, copy, wakeup and
  thread inventories belong in qualification evidence, alongside correctness and
  resource-lifetime checks.

## Language roles

| Layer | Role |
| --- | --- |
| C++20 core | Bounded channels, complete-message senders, endpoint readiness, RPC tracking, ownership and publication |
| C99 wire/lite runtime | Portable envelope/stream framing and bounded service dispatch using application buffers and callbacks |
| Generated C++20/C99 | Typed application records/codecs and explicit integration with the corresponding public runtime |
| Generated hosted Python | Checked portable codecs and an explicit wire-session client; application-owned I/O and deadlines |
| Python stream adapter | Bounded caller-driven nonblocking callback progress; no descriptor ownership or worker thread |

Python is an independently implemented hosted adapter whose compatibility is
checked against the C/C++ wire implementations. It is not a shared-memory ctypes
facade, and its process memory/timing is not claimed to be allocation-free or
hard real-time. Language integrations must be demonstrated through shared golden
vectors and actual interoperability, not inferred from matching type names.

## Representative application

A multi-process data-acquisition application can publish one acquired block to
several consumers while serving control RPCs and notifications. Storage may stall
without blocking diagnostics or networking consumers; bounded delivery outcomes
make that backpressure explicit. Producer and consumer references keep backing
memory live until every accepted reader finishes. Native notifications represent
readiness rather than carrying a second payload queue.

The [portable temperature example](../examples/portable/README.md) provides a
small adoption path: a generated C++ client talks through the real stream bridge
to a C99 service returning a float sample and bounded UTF-8 name. Its sample is a
model, not sensor hardware. The [DAQ campaign](../qualification/daq/README.md)
adds independent processes, typed control services, deliberate storage stalls,
shared descriptors, ownership and accounting. Modeled storage/network work is
not filesystem/network device qualification.

## Platform responsibilities

Applications/platform adapters provide clocks and wait mechanisms, serialized
access, native handles, peer identity policy, shared memory/device mappings and
actual I/O. An endpoint readiness flag alone is not a lost-wakeup protocol.
Publication, acknowledgement, queue draining and atomic recheck/arm-wait must be
ordered through the chosen platform's synchronization.

Byte-stream integrations account for partial reads/writes, bounded framing,
negotiation, interruption, EOF and reconnect generations. Shared-memory
integrations account for ABI, mapping layout, lock-free requirements, process
termination and outstanding readers. CRC checks corruption, not authentication;
routing integers and descriptors are not security credentials.

The core can run without optional event or buffer libraries. Aeolus is intended
to supply event-driven IPC integration without internal receiver threads;
Ouroboros is intended to supply bounded communication storage. Their reference
adapters support development but do not establish final package integration.

## Qualification and release boundary

Local source/package qualification, emulated execution, RTOS task execution,
hosted native tests and physical-board tests are separate evidence categories.
Cross compilation demonstrates compilation/linking, not execution. A native
platform implementation cannot be declared accepted from a compatibility layer
or another operating system's run. Short DAQ smoke tests do not establish an
endurance campaign, and observed stack high-water is not a worst-case bound.

Final integrated acceptance requires completed, qualified public APIs from
independently installed Aeolus and Ouroboros packages. Evidence must cover
standalone Aether, each dependency individually, and all three together in a
realistic multi-process DAQ workload with asynchronous RPC, subscriptions, timers,
shared ownership and backpressure. It must account for unnecessary queues,
copies, threads and context switches. Dependency defects are reported to their
owners; their repositories are not patched as part of integration.

Until those dependencies are ready, preserve the qualified local candidate and
complete independent engineering. Defer final integrated acceptance and
publication. Current interfaces and explicit limitations are documented in the
[generator guide](ipcgen-hld.md), [portable contract reference](core-idl.md),
[ARM SDK qualification](ARM_SDK.md) and linked implementation evidence.

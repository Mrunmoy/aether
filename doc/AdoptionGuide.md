# Adopting the independent Aether runtime

Choose storage and lifetime boundaries before choosing an execution adapter.
Aether owns communication state; your OS, RTOS or application owns task scheduling,
resource mappings, authorization and device quiescence.

## Communication and execution

Use a serialized local `channel` for one-context inline messages. Use the Linux
shared-memory/native adapters for different processes; a local channel is not an
interprocess structure. Native connection setup is resumed by the caller on control
readiness and a caller deadline. The API exposes data/control handles instead of
creating a receiver thread. A bounded multi-client service can hold caller-owned
session slots and retain one response per client under backpressure.

An event loop should consume the wake indication before draining communication,
process a bounded amount of work, and atomically recheck/arm waiting using its
platform's contract. Readiness is a condition, not a second payload queue.
Do not enqueue a duplicate copy of each shared-buffer message into an executor.
For explicit batched native sends, notify after any successful publication before
waiting, including partial-batch/full exits. Once publication commits, a later
wake failure does not permit retrying the same message.

The optional [blocking RPC adapter](../core/BLOCKING.md) delegates permission,
clock and progress to the caller. It requires a deadline and rejects forbidden or
recursive blocking. The platform must prevent blocking its only executor while
waiting for work that executor must perform.

## Ownership and shutdown

For inline messages, successful publication copies the bytes; source storage can
be reused. For shared payloads, descriptors are identities and ranges, never
cross-process pointers. The ownership ledger tracks a producer reference and
read-only leases. Payload mappings and device access remain platform responsibilities.

Stop publication before removing a subscription. Drain queued descriptors and
release only leases whose access has ended. A terminated process must be reaped
and device access quiesced before platform authorization permits retiring its
held leases. Other consumers' references still prevent reclaim. Reclaim failure
leaves an explicit retry state; it does not justify releasing a retired lease twice.
Close/drain data and retained responses before destroying their contexts. Destroying
an object is not an implicit distributed drain or device-revocation barrier.

## Contracts and boundedness

Keep control messages small. The portable RPC schema has six bytes of schema and
method identity inside the 48-byte request/44-byte response application envelope.
A field being bounded does not make it fit every transport. Long paths, large
arrays and acquisition blocks should use an explicitly specified descriptor or
paged protocol with ownership and capacity rules. Do not truncate silently.

Portable strings are strict UTF-8 with explicit byte capacity/count and no wire
terminator. Integer and IEEE754 codecs define little-endian representation;
Python NaN payload preservation is not promised. Read [IDL limits](core-idl.md)
and use the same schema identity/version at both endpoints.

The independent protocol and public interfaces are a major-version transition.
Old native-endian shared layouts and legacy serial envelopes are not compatible
with the versioned ATHR envelope. Migrate both endpoints together or maintain a
separately qualified translator at an explicit boundary. An old header or example
remaining during development does not establish wire or ABI compatibility.

## Qualification and optional dependencies

Build an installed-package consumer and run the applicable native/RTOS fixture.
Keep source/package hashes, exact toolchains, configuration and raw outcomes.
Use [capabilities](../docs/CAPABILITIES.md), [SDK packages](SDK_PACKAGES.md) and
[performance limits](../docs/PERFORMANCE.md) to distinguish implemented code from
executed target evidence. Linux POSIX surrogate tests and Wine are not native
macOS/Windows qualification; QEMU is not physical timing evidence.

Aeolus and Ouroboros remain optional. Final integration must consume their
completed qualified installed APIs and satisfy the four modes in
[integrated acceptance](../docs/INTEGRATED_ACCEPTANCE.md). Reference adapters are
only development aids. No dependency repository is patched to make an Aether test
pass, and independent development proceeds while qualified packages are unavailable.

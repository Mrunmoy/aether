# Shared-buffer ownership ledger

`ownership_ledger` records producer ownership and bounded read-only leases without
allocating, mapping, moving or copying payload storage. It is an independent
host-side contract implementation, not a Mnemosyne adapter or a protected-memory
implementation. The platform owns actual buffers, access permissions and device
synchronization.

Supply exclusive arrays of `resource_entry` and `lease_entry`, plus authorization
and reclamation callbacks. Arrays and callback context must outlive the ledger.
Entries may not be reset, moved or externally inspected while in use. Every call,
query and destruction must be serialized by the caller. Callbacks are synchronous
and may not reenter, throw, invalidate storage or retain argument references.

## Identities and permissions

A resource descriptor contains a 32-bit slot index, a 64-bit generation, a 64-bit
byte offset and a 64-bit byte length. A lease handle contains its own slot index
and generation. These are local ledger identities, not native addresses, wire
structures, global capabilities or proof of authorization. Cross-context users
must identify the ledger separately. Native structure padding is not a protocol.

`register_resource(caller, owner, size)` asks platform authorization to validate
registration against the candidate full descriptor. On success the producer owns
one reference. The platform must bind that descriptor to the intended actual
resource before it can be borrowed or published. Authorization of a registration
must be transactional: failure may not leave a live mapping bound to a candidate
identity that the ledger will reuse. The size is the authorized resource extent,
not a request for allocation. Zero-sized resources are permitted.

Every borrow, release and reclaim retry is separately authorized with caller,
resource owner, borrower identity, full requested range and operation. Callback
context must authenticate the real caller; numeric identities alone are not
credentials. Trusted ledger storage must not be writable by untrusted peers.
Only an authorization callback result of `ok` grants permission. Every other
callback result is normalized to `permission_denied` before any ownership change.
Authorization callbacks therefore cannot report `reclaim_failed` as though a
reference had already been retired; that result is reserved for an actual
reclamation failure after retirement.

## Exclusive producer transfer

`transfer_producer(caller, new_owner, descriptor)` transfers the single producer
reference without copying or reclaiming the resource. The descriptor must name
the current full resource. A live producer, zero outstanding leases and an
unexhausted generation are required. Failed preconditions reject before any
platform callback or ledger mutation. An already released producer, including a
resource awaiting reclamation retry, cannot be transferred.

Before calling, the old producer must quiesce all of its CPU and device access.
The authorization callback receives the old owner, the proposed new owner in the
`borrower` argument, `ownership_operation::transfer_producer`, and the candidate
**new-generation** full descriptor. This callback must authenticate the caller
and transactionally perform any required platform permission/mapping transition.
Success means that transition committed; any other return must preserve the old
identity and access and leave no new authorization behind. Every non-`ok` result
is normalized to `permission_denied`. A rejected transfer does not consume a
generation, so a later retry may present the same candidate.

After callback success the ledger changes the owner and generation with no
remaining fallible work. It returns the new descriptor and retains exactly one
producer reference. All old descriptors become stale. The new owner may begin
access only after the operation returns success. Numeric owner identities,
including whether transferring to the same identity is permitted, are platform
policy; the ledger does not grant authority from the caller's integer alone.

The operation does not revoke access itself, program an MMU, synchronize DMA or
prove quiescence. There is no forced-transfer path while borrowers remain.
Generation exhaustion rejects rather than wraps, preserving the current owner's
valid reference so it can still release the resource. The platform can refuse
any transfer it cannot implement atomically under its own permission model.

## Borrow, deliver and release

`borrow(caller, borrower, descriptor)` retains a read-only lease over an authorized
range. Bounds use subtraction (`length <= size - offset`) after checking the
offset, avoiding offset-plus-length overflow. An empty range at the end is valid.
Borrowing is accepted only while producer ownership remains active. This narrow
API does not support extending or transferring existing leases after producer
release or concurrent mutation. Exclusive producer transfer is a separate
operation, available only when no leases remain.

The producer must finish writes and synchronize devices before making a borrowed
range available. Payload contents must remain stable while any consumer can
access them. A successful borrow is an ownership reservation, not message delivery.
The publisher must retain the lease handle alongside the descriptor and record
which delivery owns it. If delivery fails before access is granted, release that
reservation through the authorized cleanup path. Partial fan-out does not roll
back previously accepted leases: each successful subscriber reservation must be
accounted for independently. Exhaustion leaves existing reservations unchanged.

`release_producer` requires the current full-resource descriptor, closes further
borrowing, and ends producer access. Each consumer calls `release_lease` only
when it and all devices acting for it have stopped accessing the buffer. The
platform may authorize a supervisor to perform cleanup only after access has
been demonstrably quiesced or revoked. A timeout, cancellation request, dead
process, removed subscription, or terminated endpoint is not by itself proof
that a device has stopped reading. There is no force-reclaim operation.

Reclamation is attempted only when the producer is released and every lease is
retired. The injected callback receives the full resource descriptor. It must
return success only when reclamation has committed; failure must preserve the
resource for retry. Failed reclamation leaves its slot occupied with zero live
references and returns `reclaim_failed`. The release itself still committed:
a retired lease cannot be released twice. Use `retry_reclaim` with the full
resource descriptor. A failed callback never makes the slot reusable.

Successful reclamation retires the resource. Reuse increments generation;
resource and lease generations never wrap. Exhausted slots are permanently
unavailable. Duplicate releases and stale identities are rejected before any
callback. A successful producer release with outstanding leases means ownership
was relinquished, not that storage was reclaimed.

`counts()` reports active resources, producer references, leases and resources
awaiting reclamation retry. It is a bounded diagnostic scan and has no permission
or synchronization meaning. Destruction performs no cleanup. Before destroying
the ledger or its backing storage, retire leases, release producers, resolve
pending reclamation and quiesce all callers. Failing to complete that protocol
leaves platform resources requiring external recovery.

## Bounds and qualification

Registration scans at most the resource capacity; borrowing scans at most the
lease capacity. Exclusive transfer, releases and retry perform constant local work. Snapshot work
is linear in resource capacity. Callback work and hardware synchronization bounds
are supplied by the platform. The ledger uses no allocation, atomics, locks,
threads, or scheduler. It does not claim ISR safety or concurrent progress.

Tests cover capacity-one resources and leases, partial fan-out exhaustion,
authorized release accounting, independent subscriber release order, producer
release before consumers, failed reclaim retention/retry, stale resource and
lease reuse, permission denial, zero-sized ranges, maximal integer extents and
subtraction-checked ranges. Transfer tests cover pre-callback validation, busy
leases, denied transitions with unchanged ownership, candidate descriptor
semantics, stale old descriptors, old-owner rejection with a new descriptor,
new-owner borrowing/release and pending-reclaim rejection. They use callbacks
rather than actual shared-memory
mappings or device revocation. Generation exhaustion is guarded in production
but a full 64-bit rollover campaign has not been executed.

## Borrower termination

A consumer can terminate after dequeuing a descriptor but before acknowledging
its lease. `retire_borrower(caller, borrower)` scans the fixed lease table and
retires that borrower's remaining leases without requiring their lost handles.
It neither kills a process nor revokes a device mapping. The platform must first
establish complete CPU/device quiescence and must authorize each retirement using
the distinct `ownership_operation::retire_borrower` callback operation.

Stop new publication, transfer the queue's consumer role only after quiescence,
and finish subscription cleanup before bulk retirement. This removes queued
leases normally; bulk retirement handles those already dequeued. Drain or discard
old acknowledgements as stale, and never reuse the borrower identity until all
recovery is complete. With Elysium this boundary belongs to privileged domain
termination and device/mapping revocation, not an untrusted timeout notification.

Retirement is bounded by the supplied lease capacity and permits partial progress.
The result reports matched, retired, denied and reclamation-failure counts, with
the first error status. Denied leases remain live. Other borrowers and producer
references remain live. A reclamation failure still retires its lease and leaves
the resource available for explicit `retry_reclaim` using the owner's retained
full descriptor. Repeating borrower retirement cannot double-release retired
leases; it does not retry resource reclamation.

The Linux process test kills and reaps a consumer after it dequeues one of two
publications without acknowledging its handle. Queue cleanup and authorized
borrower retirement recover both references, while another active consumer's
lease prevents reclamation until its normal release. No device or hostile-peer
revocation guarantee is inferred from that fixture.

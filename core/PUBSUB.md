# Shared-buffer publication

`publisher` performs bounded brokerless fan-out through an exclusive channel
per subscription. Every delivery consists of a buffer descriptor and its own
read-only ownership lease. Payload bytes remain in platform-owned memory; they
are not copied into subscriber queues. Consumers progress independently.

The caller supplies a subscription-entry span, ownership ledger, and an empty
channel for each subscription. Channel objects, backing slots, ledger entries,
and callback context must outlive all users. A queue must be exclusive to its
subscription: callers must not inject or remove raw messages, reopen it, replace
its storage, or share it with another publisher. Use `publisher::receive` to
consume deliveries. Closing a queue rejects future publication while preserving
queued items for cleanup. All operations require caller serialization; this is
an in-process model, not qualified concurrent or interprocess communication.

`subscribe(topic, borrower, queue)` associates a typed-contract/topic identifier
with the borrower identity supplied to `ownership_ledger::borrow`. Subscription
handles are local index/generation pairs, not security capabilities. They are
invalidated on successful unsubscribe; reuse increments the generation without
wrapping. The platform authenticates callers and authorizes buffer operations
through the ledger. Registering a subscriber does not grant resource access.

`publish(caller, topic, descriptor, results)` first counts matching subscriptions
and validates the result span. Insufficient output capacity causes no queue,
lease, or result-buffer changes. It then attempts each active matching subscriber
independently, in table order:

1. A full queue rejects that subscriber without acquiring a lease.
2. Otherwise, the ledger must authorize and create one lease for that borrower.
3. The descriptor and lease are enqueued as one complete ordinary channel message.
4. If enqueue fails, the new lease is released. If release is denied or otherwise
   fails before retiring the lease, the subscription retains it for cleanup.

The overall `ok` result means attempts completed, not that all subscribers
accepted delivery. Inspect every `subscriber_delivery` and aggregate delivered,
rejected, cleanup-pending, and reclaim-failure counts. No reliable delivery is
silently overwritten or coalesced. Queue and lease exhaustion are explicit;
partial fan-out is permitted. Later subscriptions can fail when earlier ones
consume the remaining lease slots. No all-or-nothing delivery or fairness claim
is made. An unmatched topic succeeds with zero attempts and does not validate
or acquire the resource.

`receive(subscription)` removes one descriptor and transfers responsibility
for its lease to the consumer. The consumer resolves/maps the descriptor only
through platform-authorized mechanisms. After all CPU and device access has
ended, it must explicitly call `ledger.release_lease(caller, received.lease)`
and check the result. Unsubscribing never revokes leases already received by
consumers, even if the producer has released its resource reference.

`unsubscribe(caller, subscription)` stops new delivery to that subscription,
retries any retained rollback lease, and drains at most the queue's initial
pending count. Every dequeued lease is explicitly released. If release fails
before retirement, that lease remains recorded in the subscription and cleanup
stops; call unsubscribe again after correcting the platform condition. Consumers
cannot receive from a draining subscription. Each cleanup result reports counts
for that call and whether removal actually completed.

The ledger's `reclaim_failed` result means the lease has already been retired.
It is counted and propagated, but does not prevent removing an otherwise drained
subscription. The resource remains in the ledger for the owner to call
`retry_reclaim` using its retained full descriptor. Do not release the retired
lease again. Multiple reclaim failures during a drain are counted individually.
The resource owner must retain full descriptors until reclamation is confirmed.

`retry_cleanup` releases a retained failed-send/dequeue lease without consuming
more queued items. A subscription with such a lease rejects further publication
until cleanup succeeds. `shutdown` stops new subscriptions and publication;
existing deliveries remain consumable and subscriptions must be explicitly
unsubscribed. Destruction performs no hidden revocation or platform callbacks.
The caller must finish cleanup and quiesce users before releasing storage.

## Descriptor message representation

All fields are unsigned little-endian; the topic is channel contract metadata.
The complete descriptor is 40 bytes, below the channel's 64-byte inline limit.

| Offset | Width | Field |
|---:|---:|---|
| 0 | 4 | Resource index |
| 4 | 8 | Resource generation |
| 12 | 8 | Range offset |
| 20 | 8 | Range length |
| 28 | 4 | Lease index |
| 32 | 8 | Lease generation |

No payload pointers are transmitted. The receive helper checks exact size,
topic, nonzero generations, and offset/length arithmetic. It does not authenticate
arbitrary descriptors from outside its exclusively owned queue. A malformed
message indicates violated storage/queue ownership; it is reported without
attempting to release an untrusted lease identifier. This representation is
not a version-negotiated interprocess wire protocol.

Tests cover independent subscriber progress, queue and lease exhaustion, partial
fan-out, result-span prevalidation, resource range preservation, stale
subscription handles, retained rollback leases, cleanup denial/retry, reclaim
failure accounting, and preserving in-flight consumer leases on unsubscribe.
Checks remain enabled in Release builds. Platform mapping, real process
termination, concurrent access, and device quiescence are not qualified here.

## Injected descriptor queues and remote consumers

The `publication_queue` overload targets a transport directly. It contains only
non-owning sender, producer-side inspection and consumer-side receive callbacks;
no additional message storage is allocated. `as_publication_queue(channel&)`
preserves the local channel path. The Linux shared-memory adapter sends the same
40-byte descriptor directly into its actual bounded shared queue. Duplicate
context registrations are rejected; callers must not register aliases of one
underlying queue through different contexts.

A remote consumer reads its attached transport view and uses
`decode_publication` to check descriptor syntax. This decoder is not an
authorization or mapping operation: the platform must authenticate the sender,
validate the resource identity/generation/range against its mapping, and retain
the lease while any CPU or device access remains possible. Acknowledgements
carry the lease identity back to the ledger owner and must be authenticated as
the correct borrower before release. Timeout alone never proves quiescence.

`publisher::receive` and `unsubscribe` consume the subscription queue. With a
remote consumer these calls require an explicit platform-controlled transfer
of the consumer role after it and its devices are quiescent. They must never
race that consumer. Unsubscribe releases only descriptors still in the queue;
leases already held by a consumer remain live. Invalid transport metadata or
cleanup failure leaves the subscription stopped and retryable.

The development process test publishes one shared 4096-byte resource 32 times
to an independently executing consumer while a capacity-one slow subscription
retains its first delivery. It verifies fast=32, slow=1, rejected=31 and one final
reclamation after all 33 leases retire. Acquisition bytes are initialized once
and read in shared memory; only descriptors and 12-byte acknowledgements move
through queues. This finite fixture is not the continuous DAQ acceptance run.

# Native endpoint readiness

`endpoint_registry` binds caller-owned bounded registration entries to injected
platform authorization and payload-free notification callbacks. It requires
neither framed messages nor an event executor. Registration takes linear time
in the configured capacity; other operations perform constant local work.
Each operation may invoke synchronous platform callbacks, whose runtime and
resource bounds are the platform's responsibility.

Create an array of `endpoint_entry` objects and pass its span plus an
`endpoint_platform` to the registry. Storage and callback context must outlive
the registry. Storage is exclusive to that registry; it must not be moved,
reconstructed, shared with another registry, or externally modified while in
use. The registry is non-copyable and non-movable. Both callbacks are required;
an invalid configuration rejects operations without calling either callback.

`register_endpoint(caller, owner)` asks the platform to authorize registration,
then allocates an available entry and returns its index and generation.
`notify`, `acknowledge`, `readiness`, and `unregister_endpoint` first validate
that handle, then ask the platform to authorize the requested operation for
the entry's stored owner. Identity integers are not credentials: the platform
must authenticate the execution context and enforce permissions. Aether does
not create a protection boundary against code that can overwrite its storage.

Handles are scoped to one registry and its storage lifetime. Different
registries can issue identical index/generation values for different owners.
Code crossing registry boundaries must carry the registry identity separately
and route to the correct registry; the handle is neither a global identifier
nor a capability. Unregistration immediately invalidates the handle. Reusing
that entry increments its generation. Generations never wrap; an exhausted
entry cannot be reused. This boundary guard is implemented, but a complete
64-bit exhaustion run has not been performed.

`notify` records a readiness condition and invokes the native notification
callback. After successful delivery, further notifications coalesce until an
authorized consumer calls `acknowledge`. A failed delivery returns the
callback's failure and retains readiness; another `notify` retries delivery.
`readiness` polls the condition without clearing it or retrying a signal.
Acknowledging a failed signal is valid when a polling consumer begins draining
the condition. Successful unregistration cancels any pending readiness.
Readiness represents a level, not an event count; use a message channel when
every occurrence needs independent delivery accounting.

All registry operations and represented-condition changes must be serialized
by the caller. Producers publish the condition before notifying, within their
serialization boundary. Consumers acknowledge before draining the condition;
a producer update after acknowledgement can then deliver a fresh native signal.
Do not acknowledge again after draining: that could erase a later producer update.
Before sleeping, the consumer must atomically recheck the represented condition
and arm its wait under platform serialization shared with producer publication
and notification. The platform must ensure that a signal delivered during this
transition either prevents the sleep or wakes it. Clearing or consuming native
signals must be coordinated in that same protocol. This registry supplies no
atomic wait operation, and clear-before-drain alone is not a lost-wakeup guarantee.
Callbacks run synchronously and must not reenter this
registry, throw, invalidate its storage, or retain argument references. They
may copy handles into platform-owned state. Native signals queued by the
platform may outlive unregistration; their eventual handlers must validate
the handle against the registry before acting. Platform native-handle cleanup
and protection-domain termination remain platform responsibilities.

Destroying the registry does not call platform cleanup or deliver callbacks.
The caller must unregister active endpoints and quiesce users before destroying
storage or callback context. No allocation, locks, threads, ISR safety,
concurrent wakeup guarantee, or actual OS/RTOS integration is implied by this
serialized host-side mechanism.

Tests cover capacity one, permission denial, coalescing, acknowledgement,
native delivery failure and retry, cancellation on unregistration, stale
handles after reuse, the identity scope of two independent registries, and
clear-before-drain operation with a bounded message queue and later notification.
The queue test is a serialized functional model; it does not qualify native waits.
Checks remain active in Release builds.

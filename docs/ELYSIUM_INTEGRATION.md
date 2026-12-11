# Elysium communication boundary

The portable core can be used within kernel code or an application without
linking Elysium. Elysium must not depend on Aether's hosted runtime. The current
core requires serialized calls; it supplies neither scheduler synchronization
nor safe entry from arbitrary interrupt contexts.

## Privileged mechanisms

The platform authenticates the calling protection domain before authorizing an
operation. Integer caller IDs passed to a core callback are claims, not evidence
of authority. `endpoint_platform::authorize` and `ownership_platform::authorize`
must consult privileged context, including resource and destination permissions.
Returning success without authenticating that context creates no isolation.

The platform owns memory mappings, DMA/device completion and revocation. A
`buffer_descriptor` names a resource slot, generation and checked range; it
never grants a mapping by itself. An ownership ledger records references and
invokes the platform's reclaim operation only after the producer and all leases
retire. Successful reclaim must mean the storage is no longer accessible through
those permissions. A failed reclaim remains pending and consumes its resource
entry until explicitly retried.

Application termination alone does not prove a device or another domain has
stopped using memory. First revoke access and synchronize outstanding device
activity, then retire affected leases. The current core deliberately offers no
force-reclaim operation. After proving quiescence, the platform can authorize `retire_borrower` to scan
bounded ledger storage and retire the terminated domain's held leases without
disturbing other borrowers. Stop publication and drain queued leases first;
borrower identities must not be reused until recovery completes.

## Progress and native notification

Call communication operations directly from an authorized context. No executor
or receiver thread is required. Endpoint readiness invokes a native platform
notification callback and may coalesce repeated signals until acknowledgment.
Notification delivery failure retains logical readiness for explicit retry.

Consumers acknowledge before draining the represented condition. Checking the
condition and arming a native wait must be serialized with publication by the
platform. Aether's flag alone does not implement a kernel wait primitive or
prevent a lost wakeup across an uncoordinated check/sleep sequence. See the
[endpoint contract](../core/ENDPOINTS.md) for the current model.

Elysium retains direct native notification paths where the registry, message or
RPC layers add no value. Aether does not intercept scheduling, interrupts or
context switches. The asynchronous request tracker accepts caller-provided
monotonic ticks; Chronos or native kernel time may supply them without becoming
a core dependency.

## Current model and remaining integration

The endpoint and ownership unit models execute injected authorization,
notification and reclamation callbacks with caller-owned storage. They establish
portable accounting behavior, not MMU/MPU enforcement, real kernel wakeup
behavior or protection against a peer with arbitrary shared-region writes.

The [executable capability-boundary example](../core/examples/elysium/README.md)
checks direct sender injection, bounded RPC, contract denial, revocation and stale
generations against a host endpoint fixture. It performs no real syscall or
privilege transition. The independent Linux runtime implements native
notification-backed channels and process termination recovery; see the [capability/evidence matrix](CAPABILITIES.md)
for executed scope. No Elysium repository has been modified or linked by this work.
Elysium privileged mapping, notification and termination mechanisms remain
integration obligations. Existing independently tested callback and execution
boundaries are mapped in [ecosystem boundaries](ECOSYSTEM_BOUNDARIES.md). Aeolus
and Ouroboros integrations must use their independently installed qualified
packages before final integrated acceptance.

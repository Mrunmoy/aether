# Optional blocking RPC

`aether/adapters/blocking_rpc.hpp` supplies `aether::adapters::blocking_rpc` above
an existing asynchronous tracker. It allocates no storage and creates no thread,
queue, clock or OS handle. It is an optional header: ordinary core clients never
wait unless they explicitly instantiate and call this convenience adapter.

The injected driver supplies a context permission check, monotonic time and one
wait/progress step. The permission check must reject an execution context whose
blocking would prevent response delivery. For example, a callback running on the
only executor that can dispatch the response must return false. Aether cannot
infer that external scheduling relationship. Recursive calls on the same adapter
are independently rejected. Rejection happens before request publication.

Every call requires an absolute deadline. A driver step may dispatch incoming
responses into the tracker, but must return by that deadline and must not collect
this call's completion. It must wait or make progress. No implementation can
bound an arbitrary platform callback that ignores this contract. The adapter,
tracker, sender and caller-owned pending storage must remain live and externally
serialized throughout the call. There is no background completion thread.

A successful submission stays in the asynchronous state machine. The adapter
returns a collected response, timeout, cancellation or transport-failure outcome.
Transport failure stops the associated tracker and completes its other pending
requests too. A regressing driver clock cancels this call and reports driver_error;
it does not silently replace the clock or reset the tracker. Earlier terminal
outcomes remain terminal. Timer/response ordering follows the tracker's explicit
call order; the driver must dispatch timer expiry before a response if its platform
policy requires that ordering.

If response storage is insufficient, the terminal completion remains available
through the returned request key and `rpc_tracker::take`. This preserves output
and avoids losing a response merely because a synchronous caller guessed its
buffer size incorrectly. Submission rejection creates no pending request.

`tests/blocking_test.cpp` executes actual tracker transitions for response,
timeout, cancellation, transport failure, clock regression, reentrant rejection,
forbidden blocking context, full pending storage and retained output. The test
uses a deterministic driver; it does not claim native wait timing or scheduler
deadlock detection beyond the documented injected policy.

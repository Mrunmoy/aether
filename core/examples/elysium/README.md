# Elysium-style communication boundary

This independently executable host example uses actual Aether `message_sender`
and `rpc_tracker` public APIs. A bounded endpoint fixture stands in for a kernel
endpoint. It checks asynchronous request/response, endpoint exhaustion, per-contract
capability denial, serialized revocation and stale generation rejection. It does
not execute Elysium, perform a real privilege transition, validate user mappings,
or demonstrate hardware isolation.

A real protected adapter supplies the synchronous publication callback through a
kernel/syscall boundary. The kernel must authenticate the calling task, validate
capability rights and generation at commit, validate/copy user spans safely,
and publish all bytes or none. A non-OK result must never conceal an accepted
message. The borrowed binding and its generation must outlive pending operations;
revocation, task death, shared mappings and device quiescence belong to the OS.

The sender adapter holds a binding only: it adds no staging queue, receiver thread,
allocator or scheduling policy. This fixture has exactly one bounded channel per
direction, each representing the platform endpoint. Local RPC framing and result
copies remain the documented inline RPC copies. Actual kernel copy counts, wakeup
costs and context switches need measurement in that OS and are not inferred here.
Use an injected endpoint notification callback/native wait to wake the owning task;
Aether does not choose its scheduler or run loop.

```sh
cmake -S core -B /tmp/aether-boundary -DAETHER_CORE_BUILD_EXAMPLES=ON
cmake --build /tmp/aether-boundary --target aether_elysium_boundary
/tmp/aether-boundary/aether_elysium_boundary
```

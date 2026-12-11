# Bounded Linux shared-memory message transport

This standalone C++20 transport copies inline messages through caller-owned,
pointer-free shared regions. It depends on neither the hosted Aether runtime nor
ecosystem buffering libraries. It does not allocate/map memory, create threads,
connect peers, deliver native notifications, or provide a hardware driver. The
caller supplies mappings and drives progress by polling.

```sh
cmake -S transports/shared_memory -B build/shared-memory -DCMAKE_BUILD_TYPE=Release
cmake --build build/shared-memory
ctest --test-dir build/shared-memory --output-on-failure
```

Link `aether::shared_memory`; include `aether/transports/shared_memory.hpp`.
The standalone build deliberately rejects non-Linux targets pending qualification.

## Public contract

`shared_region_size(capacity)` returns the required byte count, including metadata.
Capacity is a power of two from one through 2^30, subject to the platform's checked
address-size limit. Each message contains a 32-bit contract identifier, a byte
length, and at most 64 copied payload bytes. Empty messages are valid.

The region base must be 64-byte aligned. `initialize_shared_region` constructs its
metadata and slots in writable caller storage using placement construction, not
heap allocation. Initialization requires exclusive access and a nonzero generation.
The platform publishes the initialized region to peers only after initialization
returns. Each process independently maps the same backing and calls
`shared_channel::attach(region, expected_generation)`.

Attachment checks alignment, available size, magic, version, metadata/slot sizes,
capacity, recorded region extent and expected generation. An unsuccessful attach
leaves the existing local view unchanged. Successful attach freezes capacity and
base address into the process-local view. Shared metadata contains no pointers.
Messages can therefore be exchanged through mappings at different virtual addresses.
The region remains mapped, exclusively managed and immutable in layout throughout
all attached operations. Attachment is not a permission or peer-identity check.

Exactly one producer owns `send` and `shutdown`; exactly one consumer owns `receive`.
Each role serializes its own operations, and both roles may run concurrently.
Reattaching or destroying a view must not race operations on it. Input and output
spans must contain valid storage disjoint from the shared region. A successful send
copies the payload before publishing the new head with release ordering. The
consumer acquires head before reading slot data and releases tail only after the
copy is complete. The producer acquires tail before reusing a slot. A rejected send
or undersized receive leaves queue contents unchanged.

Counter arithmetic is modulo 2^32. Power-of-two capacity and the 2^30 upper bound
preserve slot selection and the bounded producer/consumer distance through counter
wrap. No counter reset occurs during normal operation. The current tests exercise
100,000 exchanges per direction, not a full 32-bit counter rollover campaign.

## Shutdown and peer failure

The producer serializes `shutdown` after its last send. Further sends return
`closed`; accepted messages remain available to the consumer. An empty consumer
acquires shutdown and reloads head before returning `closed`, ensuring it does not
miss the producer's final publication. A consumer cannot request concurrent close
through this API; cancellation must be coordinated by the platform.

A process may stop during slot copying. A slot is not visible until its complete
publication; abandoned unpublished bytes are not a message. If a producer dies
without shutdown, an empty receiver may keep returning `empty`. Peer liveness is
an external platform concern, not inferred from queue contents.

After failure, the platform must stop/reap failed processes and quiesce every
remaining reader, writer and device before abandoning views and rebuilding the
region with a fresh generation. Old generations must never be reused for the same
platform resource identity, including after counter exhaustion or reboot; use a
new resource identity if that cannot be guaranteed. Initialization does not inspect
or increment old generations and must never be used as concurrent recovery.
Rebuild discards pending copied messages; the platform must record those delivery
cancellations. No leases or shared payload ownership are stored by this transport.
An already attached view is not protected against unsafe concurrent region rebuild.

## ABI, trust and progress limits

This is a compatible-memory representation, not the portable wire envelope.
Participants must use the same supported compiler/standard-library atomic ABI,
native byte order and layout. Layout sizes and version are checked but do not
establish arbitrary cross-ABI compatibility. All metadata and slot fields are
native fixed-width integers; only local views contain pointers.

The build requires `std::atomic<uint32_t>::is_always_lock_free`. Qualification uses
Linux shared mappings with coherent lock-free machine atomics across processes.
ISO C++ language-level atomic guarantees alone do not establish this interprocess
platform contract. No Cortex-M, RTOS, Windows or macOS qualification is claimed.

Operation bounds are constant metadata work plus at most 64 copied bytes.
Initialization is linear in configured capacity. No operation waits for the other
role. The implementation does not claim scheduling fairness, wait-free execution,
or native notification/wakeup behavior. Polling and CPU utilization are caller
policy.

Receive checks message length and queue distance before indexing/copying; send
checks queue distance before slot reuse. Invalid metadata returns `invalid_layout`.
However, these checks do not protect against an arbitrary concurrent writer that
can modify all shared metadata or payloads. The platform must restrict region
access to compliant participants and enforce resource permissions. This transport
is not a malicious-peer protection boundary.

## Executed qualification

Standalone GCC 11.4 and Clang 20.1.8 Release builds passed on Linux x86-64.
The GCC ASan/UBSan Debug test also passed outside the ptrace sandbox so LeakSanitizer
could execute. This is real process execution, not a thread-only model:

- Two `fork` processes each send and receive 100,000 messages through two directional
  regions. The child maps the backing at a different virtual address and removes
  its inherited mapping before exchange.
- Every sequence, contract identifier, payload length and payload byte is checked;
  checksums and backpressure rejection counts are printed for both processes.
- Capacity-one operation covers full rejection, undersized receive preservation,
  maximum payload, empty/drained states and producer shutdown with pending data.
- Initialization/attachment checks cover invalid capacity, alignment, region size,
  unsupported layout version and stale generation.
- A separate child publishes a message and is terminated. The parent reaps it,
  rebuilds under exclusive access, rejects the old generation and exchanges a fresh
  message without observing stale contents.

Polling loops have 20-second deadlines; process alarms and a 60-second CTest timeout
bound the overall test. These are finite qualification runs, not eight-hour
endurance evidence or latency benchmarks. On this ABI the observed region costs
are 328 bytes at capacity one and 1,408 bytes at capacity sixteen. The library's
GCC Release undefined-symbol audit reported only `memset`, with no heap/thread/OS
imports; this is a link-dependency inspection, not a system-wide allocation trace.

## Direct asynchronous RPC adapter

When built alongside `aether::core`, `aether::shared_sender` exposes
`aether/transports/shared_sender.hpp`. Its `as_sender(shared_channel&)` borrows the
attached view and passes requests/responses directly to the shared transport.
It creates no staging channel, thread or executor. Core RPC retains only its
bounded pending/completion entries. The mapping and view must outlive the sender.
An invalid shared layout maps to `core::error::transport_failure`.

`aether_shared_rpc_tests` verifies direct request/response correlation and
backpressure through caller-owned regions. This adapter test itself is a
same-process test; the separate transport test supplies cross-process evidence.

`aether_process_rpc_tests` adds actual independent-process RPC evidence: 1,000
batches of sixteen requests with persistent contexts and different virtual
mappings. The server responds in reverse order. Exactly 16,000 requests produce
12,000 collected responses, 2,000 cancellations and 2,000 timeouts; all 4,000 late
responses are rejected. This remains finite qualification rather than endurance.
## Installed consumption

The standalone CMake project installs the `aether_shared_memory` package and
`aether::shared_memory` target without requiring the communication core:

```cmake
find_package(aether_shared_memory 0.1 REQUIRED CONFIG)
target_link_libraries(application PRIVATE aether::shared_memory)
```

Applications using the optional direct RPC sender explicitly request its core
dependency. This adapter adds no staging channel or receiver thread:

```cmake
find_package(aether_shared_memory 0.1 REQUIRED CONFIG COMPONENTS sender)
target_link_libraries(application PRIVATE aether::shared_sender)
```

Both forms are exercised by `tests/consumer` against installed, extracted SDKs.
The package retains the Linux/compiler/atomic ABI requirements described below.

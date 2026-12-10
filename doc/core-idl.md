# Portable C++20 IDL bindings

The `core_cpp` backend adds caller-storage codecs and typed asynchronous RPC
bindings to Aether's existing IDL compiler. It reuses the existing lexer and AST with a portable-only parser subclass. The `cpp`, `c_api`, `python`, and `aether_lite` backends retain their
existing behavior and output formats.

```sh
python3 -m tools.ipcgen tools/ipcgen/test/fixtures/core/sensor.idl \
    --backend core_cpp --service-id 42 --schema-version 3 --outdir generated
```

This creates `sensor_core.hpp` and `sensor_schema.json`. Include the generated
header and link `aether::core`. The header requires C++20, but no exceptions,
RTTI, allocator, hosted client base, executor, or background thread. IDs and
versions accept decimal or `0x` CLI notation. Both flags are mandatory for this
backend and rejected for legacy backends so they cannot be silently ignored.

## Supported schema subset

Supported values are signed and unsigned 8/16/32/64-bit integers, booleans,
32-bit enums, structures, fixed arrays, and bounded variable sequences of those values. Enums use explicit
nonnegative 32-bit values; aliases are allowed. Nested structures must follow the
existing declaration-before-use rule. Arrays have bounds from 1 through 64;
each standalone type must encode to at most 64 bytes. Structure nesting is
limited to 16 levels. Generated types and members use snake_case names in
`aether::generated::<service_name>`.

The backend rejects strings, floating-point values, and unsupported types rather
than silently omitting them. Portable notifications and topic contracts are
described below. Legacy backends continue to
support their existing strings, floats, and notifications. In particular, no
new semantics are assigned to the legacy `string[N]` representation.

The semantic pass checks service/method/version ranges, enum values, fixed bounds,
encoded sizes, C++ keywords, ASCII identifier syntax, and collisions introduced
by snake_case conversion or generated declarations. Leading underscores and
double underscores are rejected. Method IDs must be unique and nonzero. The
backend validates the entire schema before creating output files.

## Identities, representation and compatibility

The explicit service ID is the core message `contract_id`; it is not a new hash
of the service name. Applications must assign unique service IDs across their
own routing domain. The generator does not provide a global service registry.
Renaming a service or method changes C++ symbols but does not change its explicit
wire identity. Method IDs must never be reused for a different contract while
older peers can still be present.

Each generated request and response application payload begins with:

| Offset | Width | Encoding |
|---:|---:|---|
| 0 | 2 | Nonzero schema version, unsigned little-endian |
| 2 | 4 | Nonzero method ID, unsigned little-endian |
| 6 | variable | Fields in IDL declaration order |

The core RPC correlation prefix surrounds this application payload. The current
core limits therefore leave **42 request-field bytes** and **38 response-field
bytes** after the six-byte schema/method prefix. Oversized schemas fail generation
with their exact request/response sizes. Each emitted value has a
`k_<name>_max_encoded_size` and `k_<name>_min_encoded_size` constants;
`k_<name>_encoded_size` remains an alias for the maximum; no native `sizeof` or padding forms part of its
encoded representation.

Integers are little-endian fixed-width values; signed integers preserve their
two's-complement bit representation with `std::bit_cast`. Booleans encode as
exactly zero or one. Decoders reject other boolean encodings and undeclared enum
values. Arrays concatenate their fixed number of elements. Structure fields are
encoded individually, without native padding.

Versions match exactly; there is no schema negotiation or implicit conversion.
Change the schema version when changing an existing method's encoded shape or
meaning. Adding a new method with a previously unused ID can retain the version
if every existing contract remains unchanged; older servers report unknown
methods. The deterministic JSON manifest records IDs, field order/types/bounds,
and encoded sizes for review. It does not automatically compare release history
or prove compatibility with an older manifest.

These application codecs are separate from transport framing. They are not
wire-compatible replacements for legacy native-layout C++ output, legacy
Aether-lite framing, or the existing Python client protocol. Cross-language
portable bindings remain a later migration step.

## Codecs and asynchronous client

`encode_<type>(value, output_span)` checks capacity and validates values before
copying its bounded temporary encoding to the caller. Failure leaves the output
unchanged. `decode_<type>(input_span, value)` requires the exact actual encoded length,
decodes into a temporary value, and updates caller output only on success.
The same functions are generated for each method's request and response types.
Input/output spans must refer to valid live storage; no raw pointer is serialized.

A generated `client` borrows a caller-owned `core::rpc_tracker`, which already
borrows a `message_sender` and pending-entry span. For example:

```cpp
namespace sensor = aether::generated::sensor;
sensor::client client(tracker);
sensor::ping_submission submitted = client.submit_ping({}, {true, deadline_tick});
// Check submitted.codec and submitted.operation.status before using the ticket.
```

The application drives response reception and passes complete RPC response frames
to `client.accept_response(contract_id, frame)`. `collect_ping(ticket, response)`
returns separate codec and RPC completion results. Pending, cancelled, timed-out,
shutdown, and transport-failure results leave the typed response unchanged.
Malformed terminal response payloads are consumed, reported through the codec
status, and leave typed output unchanged. The pending entry is then reusable.
Completed responses expose the core's `remote_status`; interpret its bits as
`int32_t` for the IDL method's service status. Codec errors, local lifecycle
outcomes, and remote service status are distinct results and must all be checked.

Tickets are method-specific C++ types carrying a correlation key. Use the ticket
returned by that method's submission; manually forging or relabeling a ticket is
outside the typed API contract. Tickets are not credentials. Cancellation and
timeout remain local core semantics and do not retract messages or prevent
remote execution. The caller explicitly drives `expire`, `cancel`, transport
failure, and shutdown on its tracker.

## Server decode, execution and response retry

The generated `server` contains stateless static APIs. `inspect(contract_id, frame)`
checks service/schema/method routing and the selected request size. It does not
validate field values; call the selected `decode_<method>` before execution.
That method decodes the complete RPC request into caller-owned typed data and a
typed ticket, updating neither output on rejection.

The application executes its handler once, immediately or later using its own
bounded storage. It then calls `respond_<method>(sender, sender_generation,
ticket, int32_service_status, response)`. This encodes the response and uses the
same core message sender as ordinary RPC. The sender and caller-owned data must
remain valid for the call; no data references are retained afterward.

If response publication is rejected, retain the ticket and prepared typed output
and retry `respond_<method>`. Do **not** decode/re-execute a side-effecting handler
just to retry sending its response. No generated handler invocation, hidden
response queue, server scheduler, or automatic retry is introduced. The caller
owns outstanding server work and its shutdown/cancellation accounting. Unknown
method/schema responses are application dispatch decisions; the generated server
reports them and does not silently fabricate success.

## Bounded sequences and typed events

Only `core_cpp` adds `T[max=N]` syntax. Its generated
`bounded_sequence<T, N>` owns a fixed `std::array` named `values` and a `uint16_t`
active count named `size`. The wire encoding is a two-byte little-endian count
followed by exactly that many elements, including their own encodings for nested
structures. Empty sequences are valid; counts exceeding N reject. Inactive
storage is never transmitted. Successful decode zero-initializes inactive elements.
`T[N]` retains its fixed-array representation with no count prefix. Bounds remain
1–64 and every worst-case encoding must fit the existing type/RPC/event limits.
Use the returned successful encoder `size`, never the maximum constant, as the
transmitted or mapped descriptor length. Trailing bytes reject transactionally.

```text
struct Batch { uint16[max=3] samples; };
service Telemetry {
    [method=7] int Exchange([in] Batch value, [out] Batch result);
};
notifications Telemetry { [notify=100] void Ready([in] Batch value); };
topics Telemetry { [topic=200] void Data([in] Batch value); };
```

Notifications produce `ready_notification`, standalone encode/decode functions,
and `notifications::send_ready(sender, generation, value)` /
`decode_ready(contract_id, payload, value)`. Use an ordinary message sender such
as `as_sender(channel)`. An RPC-only stream bridge is not a notification sender.
No response, callback execution, retry queue, subscription registry, or native
readiness signalling is implied. A rejected send leaves retry decisions to the caller.

Each notification/topic ID is its explicit nonzero uint32 routing `contract_id`.
These IDs must differ from the RPC service ID and other event IDs in the schema;
applications coordinate uniqueness across separately generated schemas. Events
carry the same six-byte version/identity prefix, using the event ID instead of a
method ID. `route_mismatch` reports a wrong external notification route;
`method_mismatch` is the shared prefix codec's status for a wrong embedded ID.
Each complete event is limited to 64 bytes, including its prefix. This initial
backend does not generate arbitrary-sized acquisition-buffer codecs.

Topics produce `data_event`, independent codecs, and a `data_topic` wrapper with
`subscribe`, `publish`, `receive`, `unsubscribe`, and `decode` methods. The wrapper
uses the existing publisher's independent subscriber queues and ledger leases.
`publish` accepts a descriptor for caller-encoded immutable bytes and checks only
its minimum/maximum length; it cannot inspect the resource mapping or validate
its content. Caller-provided delivery results expose partial fan-out and rejection.
The caller establishes authorized mapping, decodes exactly the descriptor range,
and calls `ledger.release_lease` only after all access ends. Neither successful
nor failed decode releases ownership. Unsubscribe retires queued leases only;
collected leases stay the consumer's responsibility. Producer release remains
explicit. Typed handles support ordinary use; they are not credentials and must
not be manually relabelled across topics. The codecs themselves do not depend on
resource mapping or impose transport routing.

All storage lifetimes, serialization, authorization, quiescence and reclamation
requirements of the underlying sender/publisher/ledger still apply. No generated
multi-process routing, mapping, worker, or hardware safety guarantee is introduced.

## Qualification

The new pytest tests compile and execute generated C++20 with strict warnings,
`-fno-exceptions`, and `-fno-rtti`; checks remain active with `-DNDEBUG`. Linux
execution links the existing allocation-interception guard. Tests cover literal
golden byte vectors, signed integer boundaries, enum aliases, nested arrays,
transactional decode/encode errors, deterministic output, schema rejection,
out-of-order responses, timeout, cancellation, malformed completion, and response
backpressure followed by retry without rerunning the handler. Additional tests
cover empty/partial/maximal and nested sequences, count/truncation/trailing-byte
rejection, actual-length RPC, notification backpressure/routing, partial topic
fan-out, and explicit queued versus in-flight lease retirement.

Run the generator suite using the repository's Python test interface. External
autoloaded pytest plugins are not required; an isolated run is:

```sh
PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test/ -q
```

This backend does not yet qualify generated C99/Python interoperability, native
process service discovery, protected-domain authorization, or embedded execution
of the generated services. Those capabilities must not be inferred from the
standalone core and generated-host tests.

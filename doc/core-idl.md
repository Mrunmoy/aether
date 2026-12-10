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
IEEE-754 `float32`/`float64`, 32-bit enums, structures, fixed arrays, and bounded variable sequences of those values. Enums use explicit
nonnegative 32-bit values; aliases are allowed. Nested structures must follow the
existing declaration-before-use rule. Arrays have bounds from 1 through 64;
each standalone type must encode to at most 64 bytes. Structure nesting is
limited to 16 levels. Generated types and members use snake_case names in
`aether::generated::<service_name>`.

The backend rejects unsupported types rather than silently omitting them. Portable notifications and topic contracts are
described below. Legacy backends continue to
support their existing strings, floats, and notifications. In particular, no
new semantics are assigned to the legacy backends’ `string[N]` representation.
The portable backends define their own strict bounded UTF-8 representation below.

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
Aether-lite framing, or the existing Python client protocol. The `core_c` and `core_python` backends below share these portable application
encodings and the versioned transport envelope.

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
Completed responses expose the core's `remote_status`; application service statuses are in `0..0x7fffffff`. A high-bit status is a
framework failure, reported as `codec_status::remote_failure` with the original
`remote_status` and unchanged typed output. Codec errors, local lifecycle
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
ticket, int32_service_status, response)`. Negative service statuses reject before
publication; despite the legacy IDL `int` spelling, the portable application
status domain is nonnegative `0..0x7fffffff` in every portable backend. This encodes the response and uses the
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

These tests do not qualify native process service discovery, protected-domain
authorization, or embedded execution of the generated services. Those capabilities must not be inferred from the
standalone core and generated-host tests.

## Portable C99 and Python backends

Use the same schema, `--service-id`, and `--schema-version` with `--backend core_c`
or `--backend core_python`. Existing `c_api`, `python` and `aether_lite` outputs
are unchanged. The portable manifests describe identical bytes across all three
backends. The new targets support the same integer/bool/enum/struct/fixed-array/
bounded-sequence fields and six-byte schema prefixes. C-specific generated-name
collisions and C99 reserved field names reject before writing outputs.

`core_c` emits `<service>_core.h` and `.c`. Link these with `aether_lite_core`
and its protocol dependency. Records are caller-owned C structs, fixed arrays,
and bounded `{values[N], size}` fields. Enums are uint32 typedefs with prefixed
constants so values above C's signed enum range remain representable. Booleans
are validated uint8 values. Record codec functions return a prefixed codec status;
encoders report actual byte count through an output size pointer. Input values,
output buffers and size pointers must be valid live storage; size pointers must
not alias the value or byte buffer. Encoding failure preserves both output bytes
and output size; decoding failure preserves the destination. Stack scratch is
bounded at 64 bytes plus decoded record storage. There is no allocator or I/O.

Fill a caller-owned `<service>_handlers` table with a context and typed callbacks.
`<service>_register_service(runtime, &handlers)` registers the service contract;
`<service>_register_<event>(runtime, &handlers)` registers each notification
explicitly. Check every registration result; there is no hidden multi-registration
transaction. Tables/context must outlive their registrations, stay stable during
calls, and follow the portable runtime's serialized/no-reentrancy contract.
Use the runtime's explicit unregister operation before reclaiming callback state.
Missing handlers, wrong message kind, malformed schema, or insufficient response
capacity reject without executing the application handler. The dispatch wrapper
requires room for the method's maximum response before execution, so a side effect
cannot precede a predictable capacity rejection. Application callbacks must return
`0..0x7fffffff`; out-of-domain statuses and invalid prepared response values become
the runtime's framework handler-failure response. Accepted responses remain in the
runtime TX buffer: partial writes/backpressure never rerun the application callback.
`<service>_send_<event>` encodes a notification and uses the runtime's single TX slot.
Topic event codecs are emitted, but C ledger/publication wrappers are not.

`core_python` emits a standalone `<service>_core.py` using only Python's standard
library. Record codecs accept exact-key dictionaries, with lists/tuples for
arrays, integers for enum values and real `bool` values for booleans. Decode returns
fresh dictionaries/lists; bounds, enum membership, integer ranges, exact lengths,
and prefixes are checked with `CodecError`. This is hosted Python and allocates;
it makes no embedded or real-time claim. Topic records have codecs, with no shared
memory mapping or lease helper.

The generated `Client(generation, capacity=8, max_payload=64)` is caller-driven:

```python
client = telemetry_core.Client(generation=77)
offer_frame = client.negotiate()
# Application transmits bytes and assembles one complete returned envelope.
client.accept_frame(ack_frame)  # validates control contract/correlation/version/limit
request, frame = client.submit_exchange({"value": {"samples": [10, 20]}}, deadline=100)
# Application owns transmission, framing, deadlines and transport failure handling.
client.accept_frame(response_frame)
completion = client.collect(request)
```

Negotiation uses protocol version 1 control-contract offer/ack, with exact reserved
fields and the selected payload limit checked against the offer. The generation
must be nonzero and fresh for the transport session; no reconnect is implicit.
`encode_frame`/`decode_frame` implement the shared 32-byte header, bounded payload
and CRC32 trailer; CRC detects corruption and is not authentication. Client payload
limits are 16–64 bytes. `accept_frame` accepts exactly one complete envelope, not
an arbitrary stream chunk. Callers assemble bounded frames, handle short I/O and
set handshake timeouts themselves. There is no socket, hidden reader, thread or
blocking wait in the generated module.

Submission reserves a pending slot and returns `(Ticket, frame_bytes)`; this is
preparation, not a claim of successful transport delivery. On send failure the
caller cancels locally or calls `shutdown("transport_failure")`. `poll` retains all
entries; `collect` removes only terminal entries. Responses may arrive out of order;
unknown, duplicate, late, wrong-contract and stale-generation frames reject.
Malformed terminal application data is retained as a `malformed` completion;
framework high-bit statuses are retained as `remote_failure` without attempting
typed response decode. `expire(monotonic_tick)`, `cancel`, and `shutdown` are
explicit local operations; they do not send remote cancellation. Identities never
wrap. Notification methods prepare notification envelopes; accepted incoming
notifications return `(event_name, decoded_value)` directly to caller routing.
No automatic subscription or handler scheduling occurs.

Cross-language tests compile generated C99 with strict warnings and generated
C++20 with exceptions/RTTI disabled. The generated C++ client and stream bridge
invoke actual generated C99 service callbacks through fragmented frames. The
hosted Python client negotiates with and exchanges requests/notifications with
that same generated C99 service in a test process. Literal byte vectors, signed
boundaries, bounded sequences, framework errors, out-of-order completion and
ownership of pending slots are checked. This is host interoperability evidence,
not embedded board, protected-domain, or network security qualification.

## Native compiler qualification

The generated-code pytest checks use the standalone CMake project at
`tools/ipcgen/test/fixtures/core/host`, rather than invoking `gcc`/`g++` directly.
CMake 3.20+, Python/pytest, and a working native C/C++20 toolchain are required.
Missing tools or unsupported compilers fail the required checks; they are not
silently skipped. `CC`, `CXX`, and `CMAKE_GENERATOR` follow normal CMake selection.
Each test builds Release and executes checks that remain active under `NDEBUG`.
Single- and multi-configuration output paths and Windows `.exe` names are handled.

GNU/Clang/AppleClang use the existing strict warning set with warnings as errors,
C99/C++20, exceptions disabled and RTTI disabled. MSVC uses `/W4 /WX`, C++20,
`/permissive-`, disabled exception/RTTI support, and its C11 mode for the C99 source
subset (MSVC does not provide a C99 mode). The hosted test harness disables MSVC's
CRT deprecation diagnostics for its bounded `sscanf` use; runtime bounds checks
remain active. Linux C++ executables retain allocation interception. Other hosts
execute the same behavior tests without the Linux linker-specific interception.

Examples for native CI jobs:

```sh
# Linux GCC (or substitute a complete Clang + standard-library toolchain)
CC=gcc CXX=g++ PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test/ -q
# macOS with Xcode command-line tools and CMake available
CC=clang CXX=clang++ PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test/ -q
```

```powershell
# Windows runner with Visual Studio C++ tools, CMake, Python and pytest installed
$env:PYTEST_DISABLE_PLUGIN_AUTOLOAD = "1"
$env:CMAKE_GENERATOR = "Visual Studio 17 2022"
py -m pytest tools/ipcgen/test/ -q
```

Development evidence includes Linux GCC and a complete Clang 19 toolchain. A local
system Clang installation lacking its selected libstdc++ failed at CMake's compiler
check, as intended; a complete toolchain passed. Compiler-aware configuration is
not evidence of Windows or macOS execution: those native CI runs remain required.

## Generated service Cortex-M0 smoke

With `arm-none-eabi-*`, `qemu-system-arm`, and CMake on PATH, run:

```sh
python3 tools/ipcgen/test/run_core_baremetal.py --build-dir build/generated-cortex-m0
```

This separate cross-toolchain check is required when invoked and fails on missing
tools. It is not an optional/skipped native pytest test. The runner regenerates
`telemetry_core.c/.h` and the Python module from `events.idl` into its output
folder. The generated Python client/codecs produce negotiated offer/ack,
request/response and notification wire vectors in separate `.json` and `.h`
artifacts. Firmware source includes these bytes; it does not substitute code
snippets into generated handlers. The ARM build compiles the actual generated C99
source and links public `aether::lite_core`/`aether::wire` libraries. It configures
no C++ compiler and reuses the same-repository protocol fixture's linker layout,
minimal byte operations, and attributed semihosting startup pattern.

QEMU's `microbit` Cortex-M0 executes negotiation, partial/empty/maximal bounded
requests, generated callback responses, schema-version rejection before callback
execution, incoming/outgoing notifications, one-byte input/output, and response
backpressure without handler reruns. Complete response bytes, including metadata
and CRC, must equal the host-produced golden vectors. Semihosting returns both a
success exit status and a pass marker within a 20-second execution budget.
The runner records tool versions, ELF/source/vector hashes, image size, symbols,
undefined symbols and execution log; unexpected allocation/C++ runtime symbols or
unresolved symbols fail qualification.

The development ARM GCC 12.3.1 / QEMU 8.2.7 run passed with an 8,448-byte text image
and zero static data/BSS. Runtime contexts and scratch use stack storage, so zero
BSS does **not** mean zero RAM use. This smoke does not measure stack high-water,
interrupt safety, timing, physical UART/USB, or physical-board operation. It is
actual emulator execution of generated service code, not native-host execution or
cross-compilation alone. Run against the final source revision for release evidence.

## Portable floating-point representation

`float32` and `float64` encode IEEE-754 binary32/binary64 bits in little-endian
order, with no numeric integer conversion. This applies equally to scalar,
nested, fixed-array and bounded-sequence fields. C++ uses `float`/`double` and
`bit_cast` with compile-time size, IEC-559 and representation assertions. C99
uses `memcpy` through unsigned integers; compile-time checks require matching
sizes, radix, precision and exponents plus compiler IEC support (or documented
MSVC native IEEE platforms / Clang x86, AArch64, WebAssembly and RISC-V targets), and reject known mixed floating/integer byte order.
Fast-math/finite-only modes are rejected. Unsupported targets fail compilation; no arithmetic emulation is substituted.

Finite values, subnormals, infinities and negative zero retain their wire bits.
C/C++ codecs do not intentionally canonicalize NaNs; bit-pattern round trips,
including quiet/signaling payloads, are tested on qualified compilers. Application
floating operations or compiler modes that alter NaNs are outside that guarantee.
Python accepts actual `float` values (not integers/bools), uses explicit `<f`/`<d`
packing, and rejects finite binary32 overflow as `CodecError`. Python binary32
conversion rounds to its destination precision; Python NaN conversion may quiet
signaling NaNs or change payload/sign bits, so Python NaN payload round trips are
not promised. All bit patterns decode; there is no cross-language canonical NaN.
Use an unsigned integer field when opaque NaN payload preservation is required.
Transactional output and bounded-capacity rules remain unchanged.

## Bounded UTF-8 text

Portable `string[N]` is strict UTF-8 text with at most N encoded bytes, not N
characters. The wire value is a little-endian `uint16` byte count followed by
exactly that many UTF-8 bytes. There is no terminator, padding, normalization or
BOM handling. Embedded U+0000 is accepted as a normal byte. Scalar Unicode values
through U+10FFFF are accepted, including noncharacters; overlong encodings,
surrogates, invalid lead/continuation bytes and truncated sequences are rejected.

C++ exposes `bounded_utf8<N>` with fixed `uint8_t` `values` storage and `uint16_t`
`size`; C99 exposes the same members in a fixed anonymous struct. These are not
NUL-terminated C strings. Python exposes `str`, encodes/decodes strictly and
reports `CodecError` for malformed Unicode or capacity violations. C/C++ reject
invalid UTF-8 on encode as well as decode; failed operations preserve caller
outputs and written-size parameters. No allocation is introduced by C/C++ codecs.

Only `string[N]` syntax is supported for text; `string[max=N]` is rejected.
Opaque bytes remain `uint8[max=N]`. A single standalone string permits 1..62
bytes because its count also consumes the 64-byte value budget. Method prefixes
and surrounding fields count toward the existing 48-byte request / 44-byte
response limits (a lone string therefore permits 40/36 bytes respectively).
Structures containing strings can use existing fixed arrays or bounded sequences.
This supports short labels/configuration names; larger paths and bulk data need
a separate schema/transport design and are not silently truncated.

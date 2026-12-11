# Portable IDL generator: implementation guide

This guide describes the current `tools/ipcgen` implementation. The complete
contract reference is [core-idl.md](core-idl.md); runnable installation and
language examples are in the [cookbook](idl-cookbook.md).

## Source modules

| Module | Current responsibility |
| --- | --- |
| `lexer.py` | Tokenize identifiers, keywords, literals, punctuation and bracket attributes with source locations |
| `parser.py` | Shared AST declarations and recursive-descent parsing machinery |
| `core_parser.py` | `CoreParser`, `CoreField`/`CoreParam` bounds, portable topic blocks and declaration checks |
| `types.py` | Recognized source type vocabulary used during parsing |
| `core_schema.py` | `validate_core_schema`, normalized names, identity/collision checks, minimum/maximum encoded sizes and `emit_core_manifest` |
| `core_emitter.py` | `emit_core_header`: bounded C++20 codecs, typed RPC tickets/client/server and event/topic helpers |
| `core_c_emitter.py` | `records`, `emit_core_c`, shared UTF-8 validator emission, C99 codecs and lite-runtime dispatch registration |
| `core_python_emitter.py` | `emit_core_python`: record descriptions and typed method names around the embedded Python runtime template |
| `core_python_runtime.py` | Checked Python field/frame codecs, negotiation, bounded pending-call lifecycle and explicit session state |
| `__main__.py` | Validate CLI options, parse/validate schema, render outputs and write files |

## Parsing and semantic validation

`CoreParser` consumes the existing token vocabulary. It recognizes `T[N]` fixed
arrays, `T[max=N]` bounded sequences and `string[N]` byte-bounded text. A string's
bracket is capacity, not an array dimension; `string[max=N]` is rejected by
semantic validation. Services use explicit `[method=N]`, notifications
`[notify=N]` and topics `[topic=N]`. Parameters declare `[in]` or `[out]`.
Structures must be declared before use; recursive unbounded values are excluded.

`validate_core_schema` checks IDs/ranges, declared enum values, names and generated
symbol collisions, field counts and nesting. It computes minimum and maximum
encoded sizes recursively. Fixed arrays multiply element bounds; variable
sequences add a two-byte count and permit zero elements; strings add a two-byte
count plus their maximum byte capacity. It rejects over-budget structures,
requests, responses and events before emission.

The CLI defaults to `core_cpp`; `core_c` and `core_python` are explicit alternatives.
Service ID and schema version are mandatory even for the default backend. The
output basename is the normalized service name, so `Temperature` produces
`temperature_core.*` and `temperature_schema.json`.

## C++20 codec and RPC paths

Generated records contain fixed fields, `std::array` or bounded storage with
`values` and `size`. Encode writes a bounded temporary representation and commits
only after validation/capacity checks succeed. Decode checks the exact input
length, parses into a temporary record and commits on success. Inactive sequence
storage is initialized; encoded lengths use the active count, not `sizeof`.

Integer helpers shift unsigned fixed-width values into little-endian bytes.
Signed integers and floats use `std::bit_cast`; floating schemas emit compile-time
representation checks and reject fast-math/finite-only modes. Boolean and enum
validation rejects invalid encodings. UTF-8 scanning validates scalar boundaries,
overlong forms, surrogates and continuation bytes without allocating.

A generated client borrows an existing `rpc_tracker`. `submit_<method>` encodes
into bounded storage and returns separate codec/submission outcomes plus a
method-specific ticket. Complete-message response reception goes through
`accept_response`; a stream bridge instead feeds responses directly into the
same tracker. `collect_<method>` consumes a terminal completion and decodes its
application payload. Pending/lifecycle/framework failures leave typed output
unchanged. Preserve the actual ticket returned by submission; typed tickets are
not credentials and should not be forged from unrelated request keys.

Server `inspect` checks routing, schema and method size but does not replace field
decoding. `decode_<method>` produces the validated request and ticket.
`respond_<method>` encodes prepared output and calls a borrowed `message_sender`.
The application executes service side effects once and retains its own prepared
response for a full-queue retry. There is no generated scheduler or retry queue.

## C99 service path

`emit_core_c` emits a header and source. Native records use explicit-width fields
and fixed arrays; text and sequences have `values` storage plus `uint16_t size`.
Encode uses a 64-byte scratch buffer and updates output/written size only on
success. Decode builds a temporary record, checks trailing bytes and commits by
copy only after successful validation. Float bit conversion uses `memcpy` through
unsigned integers with compile-time representation guards.

The generated handlers table borrows application context and callbacks. Its
registration helper installs the service contract into an existing
`aether_lite_context`. The generated dispatcher validates schema/method/fields,
invokes the handler and encodes its response. The runtime owns its one supplied TX
slot; a queued response reports backpressure until TX is drained. Callers consume
only bytes actually accepted by I/O and stop reading when backpressured. Remove
registrations only after buffered work is drained and callbacks are quiescent.

Application service statuses are `0..0x7fffffff`; reserved high-bit values express
framework failures. Codec errors, local lifecycle results and remote status are
different outcomes. The IDL `int` return spelling does not authorize negative
application statuses.

## Hosted Python path

`emit_core_python` embeds `core_python_runtime.py` and a deterministic schema
record table. Generated encode/decode functions accept/return field dictionaries.
Integer range checks and strict UTF-8 conversion happen before frames are returned.
`struct` formats specify little-endian floats; NaN payload/sign preservation
across Python conversions is not promised.

The generated `Client` creates/accepts frames and owns bounded pending-call state,
not sockets or an event loop. Applications explicitly negotiate, submit, expire,
cancel and collect. The optional [`aether_stream`](../tools/aether_stream/README.md)
adapter drives nonblocking callbacks with byte/frame budgets and exposes readiness.
It borrows descriptors and leaves waiting, close and reconnect policy to callers.
Python allocation and execution-time behavior remain hosted-runtime properties.

## Framing, lifecycle and checks

Application payloads start with little-endian schema version (`uint16`) and method
or event identity (`uint32`). The byte-stream envelope is separate: the public
wire API supplies metadata, bounded framing and integrity checks. Neither CRC nor
an integer routing ID authenticates a peer. Native transports/platform callbacks
must implement authorization and lifetime policy.

Cancellation and timeout are local completion decisions and cannot undo remote
execution. Accepted requests must reach a terminal state and be collected before
storage reuse. Shutdown stops new work while preserving explicit drain/release
obligations. Shared publication leases remain live until their consumers release
them, independently of generated topic decoding.

For changes, run the generator pytest suite and the installed portable examples;
codec changes affecting embedded output also require the explicit generated
Cortex-M0 runner. Native test targets compile generated C99/C++20 code with strict
warnings and execute malformed/transactional/golden cases. The bare-metal runner
fails when required tools are missing, runs the actual kernel-less image in QEMU,
audits symbols and records observed stack usage with its limitations. Exact
commands and existing evidence are linked from the cookbook; no unexecuted target
should be described as qualified merely because generation succeeded.

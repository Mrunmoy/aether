# IDL and Python migration to Aether 2.0

Aether 2.0 intentionally removes the old generator backends and Python
receiver-thread transport. Old generated code, frames and runtime objects are
not compatible with the new portable contracts. Regenerate both peers and migrate
their transport integration together. Git history retains the former implementation;
there is no automatic compatibility bridge or fallback backend.

| Removed component | Replacement |
|---|---|
| `--backend cpp`, implicit default | `core_cpp` (new default): C++20 codecs, typed asynchronous client/server helpers |
| `--backend c_api` C++ wrappers | `core_c`: allocation-free C99 codecs and explicit lite service registrations |
| `--backend aether_lite` old framing | `core_c` with public `aether-lite/portable` runtime |
| `--backend python` | `core_python`: checked codecs, caller-driven client and versioned frames |
| `tools/aether_ipc` receiver thread/shared-ring runtime | `tools/aether_stream`: caller-driven bounded byte-stream adapter; shared-memory Python transport is not supplied |
| Name-derived FNV service identity | Explicit stable `--service-id` and `--schema-version` |

The C99 backend is a replacement service-codec/runtime integration, not a drop-in
ABI shim for the former C API wrappers. The new C++ client borrows `rpc_tracker`
and a sender; applications own storage, transport progress and deadlines. C99
services explicitly register generated handlers on the bounded portable runtime.
Python clients return tickets and prepared frames, retain terminal completions
until collected, and create no receiver thread. Use the stream adapter for partial
I/O and selector integration; its CLI borrows an explicitly inherited nonblocking
file descriptor. It does not discover or connect services automatically.

## Regenerate and assign identities

```sh
python3 -m tools.ipcgen service.idl --outdir generated/cpp \
  --service-id 0x104 --schema-version 1
python3 -m tools.ipcgen service.idl --outdir generated/c \
  --backend core_c --service-id 0x104 --schema-version 1
python3 -m tools.ipcgen service.idl --outdir generated/python \
  --backend core_python --service-id 0x104 --schema-version 1
```

Service IDs are nonzero uint32 values; versions are nonzero uint16 values.
Assign stable IDs within your routing domain. Method and event identities must be
explicit and valid; notifications/topics cannot collide with the service route.
Version matching is exact. Changing a field shape or meaning requires a schema
version change. Transport negotiation selects the wire protocol/capacity, not a
schema translator. Removed backend names fail before creating output files.
Use a clean output directory and remove obsolete generated sources from builds;
the generator never deletes unrelated files already present in an output directory.

## Capability and representation changes

All three backends support methods, notifications, structures, 32-bit enumerations,
integer/bool scalars, IEEE-754 `float32`/`float64`, fixed arrays, bounded variable
sequences, and strict bounded UTF-8 text. They share checked little-endian encodings
and deterministic schema manifests; no native structure padding is sent.

- `T[N]` is a fixed array; `T[max=N]` carries a uint16 active count and up to N
  values. Specify an explicit bound; unbounded dynamic collections are unsupported.
- `string[N]` is a uint16 byte count plus strict UTF-8, with no NUL terminator.
  Embedded U+0000 is accepted as a normal byte. N bounds encoded bytes, not Unicode code points.
  This changes the old raw fixed-char storage semantics. Use `uint8[max=N]` for
  opaque bytes. `string[max=N]` is not supported.
- Enums require declared nonnegative uint32 values; invalid values reject during
  decoding. Structures must be declared before use and nesting is bounded.
- Float encodings use IEEE bits and defined endian conversion. Python accepts nonfinite values but rejects finite binary32 overflow; Python
  NaN payload/signaling-bit preservation is not guaranteed. C/C++ preserve supported bit patterns.
  See the detailed contract for NaN and target-representation restrictions.
- Application statuses are `0..0x7fffffff`, despite the retained IDL `int` method
  spelling. High-bit statuses are framework failures. Negative old status codes
  require an application mapping; clients preserve framework statuses separately.
- Topic codecs exist in every backend. C++ additionally supplies ledger/publication
  helpers; C99/Python topic routing remains caller-defined. No automatic broker,
  consumer ownership policy, or Python shared-memory subscription is generated.

Every type and complete request/response/event has a checked worst-case bound.
The current RPC limits allow 42 request-field and 38 response-field bytes after
schema/method prefixes. Larger existing schemas need redesign (for example,
explicitly managed shared-buffer descriptors); silently truncating them is forbidden.
The generator validates all output before writing any generated file.

## Application lifecycle changes

Port inherited `ServiceBase`/`ClientBase` overrides to the generated request,
response and handler APIs. Execute a handler once, retain its result, and retry
only response publication under backpressure. Drive transport reception and
correlation explicitly. Collect retained terminal results before reusing pending
capacity. Cancellation and timeout retire local work; neither guarantees remote
cancellation or exactly-once execution. Choose fresh generations for reconnection.
No hidden thread, default blocking call, or name-based connection discovery is
provided by the generator. A caller may implement an explicit bounded blocking
loop on top of the asynchronous APIs where appropriate.

See [core-idl.md](core-idl.md), the portable examples, and
[the Python stream adapter](../tools/aether_stream/README.md) for public APIs and
actual execution qualification. Remaining parser/lexer tests protect the shared
language machinery; removed tests covered only the removed emitters, hashed IDs,
and old Python transport. Their removal is not additional portable coverage.


## Retirement validation inventory

Immediately before retirement, the combined generator, old Python runtime and
new stream-adapter collection contained 413 tests. The remaining collection has
155 tests; this is an intentional scope reduction, not a claim of 155 new tests.

| Test group | Before | After |
|---|---:|---:|
| Portable generator codecs, CLI and cross-language execution | 58 | 60 |
| Shared lexer and parser | 79 | 79 |
| New caller-driven stream adapter | 16 | 16 |
| Removed legacy emitters and name-hash identities | 224 | 0 |
| Removed receiver-thread Python runtime | 36 | 0 |
| Total | 413 | 155 |

The two added tests check rejection of every removed backend and mandatory,
nonzero service/schema identities across every remaining backend. All remaining
155 tests passed after retirement. Separately, generated C99 services executed
successfully in Cortex-M0 QEMU using host-produced negotiation/RPC golden frames,
bounded sequences, notifications, floats and text. The observed image text was
12,640 bytes and the measured stack high-water mark was 1,312 of 8,192 reserved
bytes for the runner's stated boot/check scope; this is an emulated smoke test,
not physical-board or exhaustive stack qualification. The installed generator
launcher also generated default C++ output with explicit IDs successfully.

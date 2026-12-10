# Aether C99 wire codec and stream parser

`aether::wire` is a standalone C99 library for the portable Aether envelope and
incremental byte-stream parsing. It has no heap, C++ runtime, mutable global state,
threads, clocks, hardware drivers or ecosystem dependencies. All stream state and
storage belong to the caller. Separate contexts can make independent progress.

```sh
cmake -S protocol -B build/wire-c -DCMAKE_BUILD_TYPE=Release
cmake --build build/wire-c
ctest --test-dir build/wire-c --output-on-failure
cmake --install build/wire-c --prefix /your/sdk
```

A pure C consumer uses `find_package(aether_wire 2 CONFIG REQUIRED)` and links
`aether::wire`. Include `<aether/wire.h>` and `<aether/stream.h>`. Headers also have
C++ linkage guards. This package requires only a C compiler; its native result and
state structures are API objects, never serialized layouts. The package version
tracks the developing Aether 2.0 API; envelope version is independently 1.

## Envelope

All multibyte fields are unsigned and little-endian, explicitly encoded byte by
byte. Offsets and sizes are independent of host alignment or structure padding.

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 4 | ASCII `ATHR` |
| 4 | 1 | Version 1 |
| 5 | 1 | Message=1, notification=2, request=3, response=4, cancellation=5 |
| 6 | 2 | Reserved zero |
| 8 | 8 | Nonzero generation |
| 16 | 8 | Correlation identifier |
| 24 | 4 | Contract identifier |
| 28 | 4 | Payload byte length |
| 32 | length | Payload |
| 32 + length | 4 | CRC-32/ISO-HDLC of every preceding envelope byte |

CRC starts at `FFFFFFFF`, uses the reflected polynomial `EDB88320`, and ends with
XOR `FFFFFFFF`. It detects corruption, not authentication. The codec checks shape,
version, bounds and integrity, not endpoint permissions, stale generations,
application schemas or RPC terminal states. Version rejection is not negotiation.

`aether_wire_encode(metadata, payload, payload_size, output, output_capacity,
max_payload)` validates all arguments and output space before writing. Rejection
leaves output unchanged. Payload and output must be disjoint valid spans; overlap
is checked. Null pointers are allowed only for zero lengths. The output becomes a
complete envelope when the call succeeds; publishing it concurrently is the
caller's responsibility.

`aether_wire_decode(input, input_size, max_payload)` validates one envelope and
returns a borrowed payload plus its consumed byte count. Trailing bytes are not
consumed. Failure returns zero metadata, a null payload and zero counts. Input must
remain stable throughout decoding and use of its borrowed view. Payload limits
bound accepted storage and CRC work; choose appropriate limits for firmware.

The independent golden request below has generation `0102030405060708`, correlation
`1112131415161718`, contract `21222324` and payload `A1 B2 C3`. Header bytes were
placed directly from field values; Python `zlib.crc32` independently gives
`DD55E4FB` over the first 35 bytes:

```text
41 54 48 52 01 03 00 00
08 07 06 05 04 03 02 01
18 17 16 15 14 13 12 11
24 23 22 21 03 00 00 00
A1 B2 C3 FB E4 55 DD
```

This matches the initial C++ core envelope. It is incompatible with legacy
Aether-lite `AA 55` framing. This package does not modify that runtime, generated
service APIs, handshake or legacy serial applications.

## Incremental streams

Allocate an `aether_stream` object and a byte array of at least
`AETHER_WIRE_OVERHEAD + max_payload` bytes, then call `aether_stream_init`. Check
its return. A rejected initialization leaves a nonnull state safely invalid.
The state object and storage must be disjoint and remain at stable addresses.
Do not copy, modify or inspect its implementation fields after initialization.
Use `aether_stream_buffered` for the buffered-byte count. Calls on a context and
its storage require caller serialization; different contexts share no mutable
state.

`aether_stream_feed(state, input, input_size, byte_budget)` accepts at most the
smaller of byte budget and input size, stopping when an entire valid frame is
ready. Input must remain stable and cannot overlap parser storage or the context
object. The returned `consumed` belongs to this call: keep unconsumed input and
resubmit it later.

A ready frame borrows parser storage. Further feed calls consume zero input and
return the same stable view until `aether_stream_consume` or `aether_stream_reset`.
Consume retires one frame while preserving any buffered suffix. Reset discards all
buffered bytes and invalidates all views; it is the explicit mechanism for a
caller-detected timeout or transport interruption. Neither operation may race a
reader of the borrowed view. A zero byte budget may process a suffix already
buffered, but accepts no new bytes.

Invalid headers and CRC failures trigger bounded suffix scans for the next full
or partial `ATHR` prefix. Rejected envelopes increment the per-call `rejected`
count, saturating instead of wrapping; discarded leading noise does not. A valid
candidate inside rejected bytes is validated normally and may be accepted. CRC
cannot authenticate intended frame boundaries. An incomplete plausible frame can
wait indefinitely unless the caller enforces a deadline and resets it.

For configured capacity C and accepted input B, conservative per-call work is
`O((C + B) * C)`: each rejection removes bytes, scans/copies at most C bytes, and
CRC costs eight fixed iterations per byte. There is no recursion. This simple
bound is explicit; no linear-time, ISR safety, lock-free or scheduler claim is
made. There is no dispatch or automatic application acknowledgement.

## Qualification and integration boundary

Executed on Linux x86-64:

- GCC 11.4 and Clang 20.1.8 strict C99 Release builds and tests.
- GCC ASan/UBSan tests outside the ptrace sandbox for LeakSanitizer compatibility.
- Pure-C consumer configured and linked from an installed package, archived and
  extracted to a separate prefix.
- Golden-vector encode/decode, every truncation, per-byte mutation rejection,
  integer identifiers, argument and overlap rejection, every stream split,
  one-byte budgets, two interleaved contexts, backpressure, concatenation, noise,
  suffix recovery, nested candidates, timeout reset and oversized lengths.

The host test executable links libc but no C++ runtime. GCC Release archive
undefined symbols are an internal `aether_wire_decode` reference and the host's
`__stack_chk_fail`; no heap symbols are imported. Embedded toolchains may supply
memory/stack-protection support according to their configuration. This is a link
inspection, not a runtime allocation trace. No MCU execution, RTOS integration or
hardware transport qualification is asserted by this package.

The C++ core wire and stream APIs now delegate to this shared implementation.
There is no parallel C++ CRC or stream parser. The core package depends on the
installed `aether::wire` target, while pure C firmware can consume this package
without a C++ compiler. Bidirectional C/C++ vectors and interleaved parser tests
cover wrapper interoperability. The legacy C99 service dispatcher is still being
migrated separately; its old frame format is not silently reinterpreted.

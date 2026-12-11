# Core wire envelope, version 1

This allocation-free envelope codec is independent of the legacy serial protocol.
It is not yet a serial transport, stream parser, negotiated connection, or generated
IDL codec. Local channels do not need to use it.

All integers are unsigned, fixed-width and little-endian. No native structures are
copied to the wire. The byte layout is:

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 4 | ASCII `ATHR` magic |
| 4 | 1 | Envelope version, 1 |
| 5 | 1 | Kind: message=1, notification=2, request=3, response=4, cancellation=5 |
| 6 | 2 | Reserved, must be zero |
| 8 | 8 | Nonzero connection generation |
| 16 | 8 | Correlation identifier; interpretation belongs to the RPC contract |
| 24 | 4 | Contract identifier |
| 28 | 4 | Payload length, bounded by caller's `max_payload` |
| 32 | length | Payload |
| 32 + length | 4 | CRC-32/ISO-HDLC of all preceding envelope bytes |

CRC uses initial value `FFFFFFFF`, reflected polynomial `EDB88320`, reflected
input/output and final XOR `FFFFFFFF`. CRC detects accidental corruption; it is
not authentication. Envelope validation neither authorizes a generation nor
verifies application schemas. Those checks belong to the receiving context.

Encoder rejection leaves output unchanged. Input and output memory must remain
stable during calls and may not overlap (overlap is rejected). Encoding is not
concurrent publication: the caller must publish the resulting span only after
success. Decode returns a borrowed payload only after all checks pass. It reports
consumed bytes so trailing envelopes can be handled separately. Failed decoding
returns no view and consumes nothing. The owner must preserve borrowed storage.

Decoder checks header structure before length/integrity: unsupported versions,
unknown kinds, nonzero reserved fields and zero generations are rejected.
Incomplete data is distinguished from malformed data. Length limits bound both
accepted size and CRC work; callers should choose small, practical limits. Every
CRC operation takes eight iterations per covered byte. This codec does not scan
for magic or recover a stream after an error. The [stream decoder](STREAM.md) adds bounded buffering and resynchronization;
its caller must supply timeout and peer rejection policy.

## Independent golden vector

The fields below were placed at their specified offsets by hand, with integer
bytes reversed into little-endian order. The CRC was independently computed with
Python's `zlib.crc32`, not the C++ implementation.

Request, generation `0102030405060708`, correlation `1112131415161718`, contract
`21222324`, three payload bytes `A1 B2 C3`:

```text
41 54 48 52 01 03 00 00
08 07 06 05 04 03 02 01
18 17 16 15 14 13 12 11
24 23 22 21 03 00 00 00
A1 B2 C3 FB E4 55 DD
```

The first 35 bytes have CRC `DD55E4FB`, stored as `FB E4 55 DD`.
Reproduce the independent CRC:

```python
import zlib
body = bytes.fromhex(
    '41 54 48 52 01 03 00 00 08 07 06 05 04 03 02 01 '
    '18 17 16 15 14 13 12 11 24 23 22 21 03 00 00 00 A1 B2 C3')
assert zlib.crc32(body) == 0xDD55E4FB
```

The codec tests check this vector in both directions, every shorter prefix,
mutation at every byte position, version rejection, output preservation,
capacity/length limits, overlapping buffers, empty payloads, all kinds, maximum
identifier values and unconsumed trailing bytes. They do not establish transport
interoperability or stream recovery.

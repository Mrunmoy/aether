# Portable IDL cookbook

Use generated contracts when callers need typed RPC or events. Use public
`channel`, `message_sender`, `rpc_tracker` and publication APIs directly for
application-defined byte contracts. Both approaches keep execution and storage
under the caller's control. See the [portable examples](../examples/portable/README.md)
for complete programs with error checks and cleanup.

## Generate the temperature contract

The runnable example uses this complete contract:

```idl
service Temperature {
    [method=1] int Read([in] string[12] requestedName,
                       [out] float32 celsius, [out] string[12] sensorName);
};
```

The CLI defaults to C++20. Every invocation requires an explicit service ID and
schema version; the service's name is not hashed into an identity. From the
repository root:

```sh
python3 -m tools.ipcgen examples/portable/temperature.idl \
  --service-id 520 --schema-version 1 --outdir /tmp/aether-temperature-current
```

For an installed generator independent of repository imports:

```sh
cmake -S tools/ipcgen -B /tmp/aether-docgen-build
cmake --install /tmp/aether-docgen-build --prefix /tmp/aether-docgen-sdk
python3 /tmp/aether-docgen-sdk/bin/aether-ipcgen.py \
  examples/portable/temperature.idl --service-id 520 --schema-version 1 \
  --outdir /tmp/aether-temperature
for backend in core_c core_python; do
  python3 /tmp/aether-docgen-sdk/bin/aether-ipcgen.py \
    examples/portable/temperature.idl --backend "$backend" \
    --service-id 520 --schema-version 1 --outdir /tmp/aether-temperature
done
```

The directory contains `temperature_core.hpp`, `temperature_core.h/.c`,
`temperature_core.py` and `temperature_schema.json`. All backends share the
application encoding; their language interfaces differ. CMake consumers can use
`find_package(aether_ipcgen 0.1 CONFIG REQUIRED)` and `AETHER_IPCGEN_COMMAND` instead
of constructing a launcher path. The portable example CMake shows the complete
build dependency chain.

## Use the generated values

C++ exposes `aether::generated::temperature::read_request` and `read_response`.
The bounded names have `values` byte storage and a `size` byte count. Submit with
`client.submit_read`, retain its typed ticket, drive response reception and call
`client.collect_read`. Check both codec and RPC status, terminal state and remote
service status before consuming response data. Cancellation/timeouts do not
retract a request already published.

C99 exposes `temperature_read_request`, `temperature_read_response` and a
`temperature_handlers` table. Register it with `temperature_register_service`
against a caller-owned `aether_lite_context`. The example's
[`temperature_device.c`](../examples/portable/temperature_device.c) handles one
modeled sample, while [`temperature.cpp`](../examples/portable/temperature.cpp)
negotiates and drives the real byte-stream bridge in three-byte fragments.

Python codecs can be used without I/O:

```sh
PYTHONPATH=/tmp/aether-temperature python3 - <<'PY'
import temperature_core as api
request = {"requested_name": "probe-µ"}
wire_value = api.encode_read_request(request)
assert wire_value.hex() == "010001000000080070726f62652dc2b5"
assert api.decode_read_request(wire_value) == request
response = {"celsius": 23.5, "sensor_name": "probe-µ"}
assert api.decode_read_response(api.encode_read_response(response)) == response
print("temperature codecs passed")
PY
```

A generated Python `Client` creates/accepts wire frames; it does not open a device
or wait for I/O. For actual nonblocking FD/socket callbacks and a complete bounded
one-RPC CLI, use the separate [Python stream adapter](../tools/aether_stream/README.md).
Do not copy a polling loop without defining timeout, completion collection,
shutdown and descriptor ownership.

## Batch samples and separate events

Save this complete contract as `/tmp/aether-telemetry.idl`:

```idl
struct Sample { uint32 tick; float32 celsius; };
struct Batch { Sample[max=3] items; };
enum Mode { Off = 0, Running = 1, };
service Telemetry {
    [method=1] int Read([out] Batch readings, [out] Mode mode);
};
notifications Telemetry {
    [notify=601] void Alarm([in] Sample sample);
};
topics Telemetry {
    [topic=602] void Samples([in] Batch readings);
};
```

```sh
for backend in core_cpp core_c core_python; do
  python3 /tmp/aether-docgen-sdk/bin/aether-ipcgen.py /tmp/aether-telemetry.idl \
    --backend "$backend" --service-id 600 --schema-version 1 \
    --outdir /tmp/aether-telemetry
done
```

The bounded batch carries a two-byte count followed by active sample encodings.
Empty batches are valid. In C/C++, `items.values` has fixed capacity and
`items.size` states the active count. `Sample[3]` would instead encode exactly
three samples with no count. Nested field encodings have no native padding.

Notifications have independent routing IDs and require caller-driven reception.
Topic helpers encode/decode values and adapt C++ publication APIs; the
application still owns subscriptions, shared storage, authorization and lease
release. Events do not imply a background dispatcher. Service 600, notification
601 and topic 602 are distinct explicit identities within this example's routing
domain.

## Choose field types and capacities

| IDL type | Representation / constraint |
| --- | --- |
| `uint8/16/32/64`, `int8/16/32/64` | Fixed-width little-endian integers; signed two's-complement bits |
| `bool` | One byte, only 0 or 1 accepted |
| Enum | Explicit nonnegative `uint32` values; undeclared values reject |
| `float32`, `float64` | IEEE-754 little-endian bits with target representation checks |
| `T[N]` | Fixed array, exactly N elements |
| `T[max=N]` | Two-byte element count and bounded active elements |
| `string[N]` | Two-byte UTF-8 byte count plus at most N bytes, no NUL terminator |
| Declared structure | Fields in declaration order; nested worst-case sizes count toward the same budgets |

Names and labels should use `string[N]`. N counts bytes, not Unicode characters;
embedded U+0000 is valid. Invalid UTF-8, overlong forms and surrogate encodings
reject transactionally. Use `uint8[max=N]` for opaque bytes. Text is not normalized.
For NaNs, C/C++ preserve encoded representation on qualified compilers, while
Python conversions may change payload/signaling bits; use an integer for an
opaque float-bit payload contract.

A standalone value is at most 64 encoded bytes. RPC request/response application
payloads are limited to 48/44 bytes including six-byte schema/method prefixes.
A lone string therefore fits at most 40 request bytes or 36 response bytes; a
standalone string fits at most 62. The generator rejects larger schemas rather
than adding queues, allocating buffers or silently truncating fields. Use shared
buffer descriptors for larger acquisition data and release each borrowed lease
after access ends.

## Review changes and qualification

Keep method IDs stable; never reuse an ID for a different meaning while older
peers can exist. Schema versions match exactly. Wire negotiation does not convert
an old application schema. Review the generated JSON manifest and keep explicit
codec, transport and remote-service errors distinct.

For code changes, the generator test suite is `python3 -m pytest tools/ipcgen/test`.
The explicit embedded runner is `python3 tools/ipcgen/test/run_core_baremetal.py
--build-dir /tmp/aether-generated-firmware`; it requires installed ARM compiler
and QEMU tools and does not silently skip missing dependencies. Its output states
emulation/stack limitations. Installed examples and ARM SDK consumers provide
separate package evidence, not universal platform acceptance.

For this documentation refresh, both shown contracts were generated with all
three installed backends, the current module's default output matched the
installed output, and the Python temperature golden round trip ran successfully.
These command checks do not claim another hardware, network or endurance run.

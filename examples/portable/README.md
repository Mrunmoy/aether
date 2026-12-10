# Portable adoption examples

Four small programs use installed public Aether packages. No source-tree library
fallback, legacy dependencies, background threads or executors are used. Each
program owns its storage, checks operation outcomes and explicitly drains/releases
accepted work. These are single-process portable examples, not native IPC,
hardware, filesystem or network qualification.

| Program | What it demonstrates |
| --- | --- |
| `portable_channel` | Two bounded messages, capacity rejection, one coalesced payload-free readiness signal, acknowledgement before drain |
| `portable_rpc` | Async response, local cancellation, explicit timeout ticks, late replies, collection; optional synchronous convenience with a caller-supplied driver |
| `portable_publication` | Shared backing bytes, descriptor fan-out, independent slow-consumer backpressure, producer/lease release and final reclamation |
| `portable_temperature` | Generated C++ client and C99 service, protocol negotiation, three-byte stream fragments, float32 sample and bounded UTF-8 sensor name |

## Build and run

Install `aether_core`, `aether_lite_core`, `aether_wire` and `aether_ipcgen` version
2 packages into an SDK prefix. The generator package requires Python 3.9 or later.
Then, from the Aether source checkout:

```sh
cmake -S examples/portable -B /tmp/aether-examples \
  -DCMAKE_PREFIX_PATH=/absolute/path/to/extracted-sdk -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-examples --config Release --parallel 2
ctest --test-dir /tmp/aether-examples -C Release --output-on-failure
/tmp/aether-examples/portable_channel
/tmp/aether-examples/portable_rpc
/tmp/aether-examples/portable_publication
/tmp/aether-examples/portable_temperature
```

Multi-configuration generators place executables under `Release/`. To build the
RPC example without the optional blocking adapter, configure a separate build
with `-DAETHER_EXAMPLE_BLOCKING=OFF`. Both modes use the same asynchronous tracker;
the adapter creates no waiting primitive or thread. Its driver must reject
contexts where waiting would block response delivery and honor absolute deadlines.

One way to prepare the SDK (use a frozen source archive for reproducible evidence):

```sh
cmake -S /path/to/source -B /tmp/aether-sdk-build \
  -DAETHER_CORE_ONLY=ON -DAETHER_BUILD_LITE_CORE=ON \
  -DAETHER_CORE_BUILD_TESTS=OFF -DAETHER_LITE_CORE_BUILD_TESTS=OFF \
  -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-sdk-build --parallel 2
cmake --install /tmp/aether-sdk-build --prefix /tmp/aether-sdk
cmake -S /path/to/source/tools/ipcgen -B /tmp/aether-generator-build
cmake --install /tmp/aether-generator-build --prefix /tmp/aether-sdk
tar -czf /tmp/aether-sdk.tar.gz -C /tmp/aether-sdk .
mkdir -p /tmp/aether-sdk-extracted
tar -xzf /tmp/aether-sdk.tar.gz -C /tmp/aether-sdk-extracted
```

## Application boundaries

The readiness callback is a local doorbell model. A real multi-thread/process
integration needs platform authentication, external serialization and an atomic
condition-check/arm-wait protocol; the endpoint registry alone does not prevent
lost wakeups. Publish before notifying, acknowledge before draining, and recheck
under platform synchronization before sleeping.

The publication example supplies one local backing array and a known resource
mapping. Integer identities are not credentials. A platform must enforce mapping
access and validate resource identity/range before providing shared-memory views.
Subscribers never own the backing resource: each accepted descriptor carries a
lease released only after reading ends. Queue rejection does not block other
subscribers, and shutdown does not revoke an in-flight lease.

`temperature.idl` fixes service ID 520 (via CMake), schema 1 and method 1. Its
12-byte names count UTF-8 bytes, have no implicit NUL terminator, and may contain
embedded NUL. The C99 handler models a 23.5 °C sample and echoes the requested
name; it does not access a sensor. The executable negotiates the wire session,
uses generated request/response codecs and drives the actual stream bridge and
C99 service runtime. The local byte link intentionally has no OS I/O; a real
transport supplies partial-write/read handling, readiness and monotonic deadlines.
Negotiated payload limits do not replace service/schema-version validation.

For Python caller-driven nonblocking I/O, see the separate
[`aether_stream` adapter](../../tools/aether_stream/README.md). It owns bounded
framing state and exposes readiness to the application event loop. The four
executables here do not claim Python temperature-service interoperability.

Recorded development build evidence is in `evidence.txt`. Final dependency
integration and release acceptance remain separate from these adoption examples.

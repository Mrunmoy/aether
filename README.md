![Aether — The Celestial Conduit](assets/banner.png)

# Aether — Portable Communication Infrastructure

![Build](https://github.com/Mrunmoy/aether/actions/workflows/ci.yml/badge.svg?branch=main&event=push)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
![Platform](https://img.shields.io/badge/Platform-Linux%20%7C%20macOS%20%7C%20Windows-informational)

**Shared-memory IPC with IDL code generation for C++, Python, C API, and C99 firmware targets.**

> **Development status:** The published line is 1.2.0. A breaking C++20 core
> redesign is in progress toward 2.0.0. Existing hosted APIs remain during migration.
> See [engineering status](docs/ENGINEERING_STATUS.md) for qualification boundaries.

## Portable C++20 core

The independent core uses caller-owned bounded storage and has no mandatory
OS, executor, thread, allocator or ecosystem dependency:

```sh
tools/build.sh release
tools/build.sh examples
tools/build.sh consume
```

Link `aether::core` from `find_package(aether_core 2 CONFIG REQUIRED)` in an
installed consumer. See [core contracts](core/README.md),
[ownership](core/OWNERSHIP.md), [RPC](core/RPC.md),
[subscriptions](core/PUBSUB.md), and the [Elysium integration boundary](docs/ELYSIUM_INTEGRATION.md).
The [Linux shared-region transport](transports/shared_memory/README.md) is optional.
[FreeRTOS qualification](integrations/freertos/README.md) executes an actual kernel
in QEMU; it is not physical hardware evidence.

The hosted APIs and examples below are the existing runtime being migrated.
Their C++17 implementation and generated bindings do not yet use the new core.

> **Important sanitizer note:** if you use **ThreadSanitizer** on Ubuntu 22.04
> with newer HWE kernels, you may hit `FATAL: ThreadSanitizer: unexpected
> memory mapping` before any test code runs. This is a known runtime/kernel
> address-layout issue with older TSan runtimes, not an Aether-specific crash.
> See [Build And Test](#build-and-test) below for the practical workarounds.

Aether gives you a typed contract between processes on the same machine, and it
reuses that same wire protocol for desktop-to-device links over serial or USB.
The default path is simple: write IDL, generate C++ bindings, implement your
handlers, and let the runtime take care of shared memory, framing, dispatch,
and notifications. If you want to understand the model before building, read
[Aether in 5 Minutes](doc/AetherIn5Minutes.md).

### Why Aether?

Aether targets low-latency local IPC and desktop-to-device links, not
distributed networking. It uses lock-free SPSC ring buffers in shared memory,
so the data path is a `memcpy` plus a one-byte wakeup signal — no kernel
round-trip per message. If you need cross-machine communication, use gRPC.
If you need a typed contract between processes on the same host, or between a
desktop app and an MCU over UART, Aether is designed for that.

| | Aether | gRPC | D-Bus | Cap'n Proto |
|---|---|---|---|---|
| Transport | Shared memory, serial, USB | TCP/HTTP2 | Unix socket + daemon | Unix socket, TCP |
| Latency | Microseconds (local) | Milliseconds | Hundreds of µs | Microseconds (local) |
| Code generation | IDL → C++, C, Python, C99 | Protobuf → many languages | XML introspection | Cap'n Proto schema → many |
| Embedded target | Yes (aether-lite, bare-metal C99) | No | No | No |
| Dependency footprint | Zero runtime deps, ~50 KB static lib | Large (protobuf, gRPC libs) | libdbus | Cap'n Proto runtime |

### The Basic Idea

![Aether comic strip](doc/diagrams/cartoon_strip.png)

### RPC And Notification Flow

![Aether RPC and notification flow](doc/diagrams/process_interaction.png)

The same runtime supports both synchronous RPC and asynchronous notifications:
the client issues typed method calls to the service host, and the service host
can independently push state changes back to the client.

## Start Here

If this is your first time in the repo, use the source-build C++ path and the
typed `echo` example. That is the canonical newcomer flow.

**Prerequisites:** C++17 compiler, CMake 3.14+, Python 3, and Linux, macOS,
or Windows. If `python3` is not on your `PATH` on Windows, use `py -3`
instead.

```bash
git clone --recursive https://github.com/Mrunmoy/aether.git
cd aether
python3 build.py -e
```

> **Forgot `--recursive`?** Run `git submodule update --init --recursive` from
> the repo root. If your clone previously picked up older SSH-based submodule
> URLs, run `git submodule sync --recursive` first, then rerun the update
> command. The submodules provide Google Test, the Vortex event loop, and the
> Ouroboros ring buffer used by the core IPC transport.

That is enough for the first success. You do not need to regenerate code or
edit any files before running the example.

Run the example in two terminals from the repository root:

Terminal 1:
```bash
./build/examples/getting-started/echo/device_monitor_server
```

Terminal 2:
```bash
./build/examples/getting-started/echo/device_monitor_client
```

## Verify

You should see output similar to:

```text
[client] device count: 2
[client] device 0: USB Audio Interface (vendor=0x1234 product=0x0001)
[client] device 1: BLE Sensor Tag (vendor=0x4321 product=0x0002)
[client] waiting briefly for notifications...
[client] notification: connected -> USB Audio Interface
[client] notification: disconnected -> id=1
[client] disconnected.
```

At that point you have already exercised:
- IDL-defined types and methods
- generated client and server glue
- request/response RPC
- notification delivery
- the shared-memory runtime under the hood

## Understand

The canonical example lives in [`examples/getting-started/echo/`](examples/getting-started/echo/). It walks
through the full flow:

1. read [`DeviceMonitor.idl`](examples/getting-started/echo/DeviceMonitor.idl)
2. optionally regenerate code with:

   ```bash
   python3 -m tools.ipcgen examples/getting-started/echo/DeviceMonitor.idl --outdir examples/getting-started/echo/gen
   ```

3. inspect the generated files in [`examples/getting-started/echo/gen/`](examples/getting-started/echo/gen/)
4. compare them with the user-written files:
   - [`examples/getting-started/echo/device_monitor_server.cpp`](examples/getting-started/echo/device_monitor_server.cpp)
   - [`examples/getting-started/echo/device_monitor_client.cpp`](examples/getting-started/echo/device_monitor_client.cpp)

The generated files are already checked in, so regeneration is only needed
after you change the IDL. If you want the short mental model before reading
more code, start with [Aether in 5 Minutes](doc/AetherIn5Minutes.md).

## Branch Out

Once the canonical path makes sense, use one of these next:

| Goal | Start here |
|------|------------|
| See the raw runtime without code generation | [`examples/getting-started/c-echo/`](examples/getting-started/c-echo/) |
| Consume a packaged SDK instead of building from source | [`examples/getting-started/sdk-usage/`](examples/getting-started/sdk-usage/) |
| Understand custom transports | [`examples/transports/serial-loopback/`](examples/transports/serial-loopback/) |
| Talk to an `aether-lite` device over serial | [`examples/transports/serial-sensor/`](examples/transports/serial-sensor/) |
| Start from a firmware template | [`examples/transports/mcu-firmware/`](examples/transports/mcu-firmware/) |
| Explore the full learning path | [Examples guide](examples/README.md) |

Other integration paths are available, but they are intentionally not the first
thing a newcomer has to choose between.

## Build And Test

```bash
python3 build.py              # build library
python3 build.py -e           # build library + examples
python3 build.py -t           # build + run all tests
python3 build.py -c -t        # clean rebuild + full test pass
```

Direct CMake:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DAETHER_BUILD_EXAMPLES=ON
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

Sanitizers:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DAETHER_SANITIZERS=address,undefined
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DAETHER_SANITIZERS=thread
```

### ThreadSanitizer on Ubuntu 22.04 / HWE kernels

On some Ubuntu 22.04 setups with newer HWE kernels, **older TSan runtimes may
fail before test execution starts** with:

```text
FATAL: ThreadSanitizer: unexpected memory mapping
```

If you hit that startup failure, the practical workarounds are:

```bash
setarch "$(uname -m)" -R ctest --test-dir build --output-on-failure
```

Or run TSan on a runner/toolchain combination that avoids the older runtime
issue:

1. use a newer Clang/GCC sanitizer runtime
2. use a runner with lower `vm.mmap_rnd_bits`

ASan/UBSan is unaffected by this note.

## Documentation

Use the docs in this order:

- [Documentation guide](doc/README.md)
- [Adoption Guide](doc/AdoptionGuide.md)
- [Aether in 5 Minutes](doc/AetherIn5Minutes.md)
- [Examples guide](examples/README.md)
- [Architecture guide](doc/architecture-guide.md)

For deeper design references, use the links from [doc/README.md](doc/README.md)
rather than treating this page as a full index.

## Performance

Aether's data path is a `memcpy` into a lock-free SPSC ring buffer plus a
one-byte wakeup signal on the control socket. There is no serialization, no
syscalls on the payload transfer path, and no intermediate daemon.

Rough order-of-magnitude numbers (single-core, Linux, Release build):

| Metric | Typical range |
|--------|---------------|
| Round-trip latency (64 B payload) | Low single-digit µs |
| Round-trip latency (4 KB payload) | ~10 µs |
| Ring buffer capacity | 256 KB per direction |
| Max single-frame payload | <= `kMaxPayload` (see `inc/FrameIO.h` / `inc/Types.h`) |

Run the benchmarks by building with `-DAETHER_BUILD_BENCHMARKS=ON` and executing
the binaries under [`bench/`](bench/) to measure on your own hardware.

## License

MIT — see [LICENSE](LICENSE).

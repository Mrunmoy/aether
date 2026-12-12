![Aether — The Celestial Conduit](assets/banner.png)

# Aether — Portable IPC Framework

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)
![C99](https://img.shields.io/badge/Firmware-C99-blue)
![Status](https://img.shields.io/badge/0.1.1-qualified_integration-blue)

Aether provides bounded messages, native readiness, asynchronous RPC and
shared-buffer subscriptions across components, tasks, processes and injected
byte streams. Callers own storage and drive progress. The communication core
creates no threads, queues outside its supplied storage, allocator, executor
or operating-system dependency.

Aether v0.1.1 is a qualified integration maintenance release of the independently
consumable Portable IPC Framework. It adds no runtime feature or wire-protocol
change. [Release scope](docs/RELEASE_v0.1.1.md) separates corrected-package finite
verification from the preserved [physical endurance evidence](qualification/integration/final_physical/REPORT.md).
The [current integration fixture](qualification/integration/current/README.md)
uses standard CMake packages for Aeolus 0.1.2 and Ouroboros 2.0.1, without ARM32
consumer workarounds. Aether itself requires neither dependency.

Historical v1.1.0/v1.2.0 tags and the v0.1.0 version reset remain intact.
After final verified publication, standalone development is feature-frozen for
[Elysium integration](docs/NEXT_MILESTONE.md).

## Quick start

Use a C++20/C99 compiler, CMake 3.20+ and Python. No ecosystem submodules are
needed for the default portable build:

```sh
cmake -S . -B build/portable -DCMAKE_BUILD_TYPE=Release
cmake --build build/portable --config Release
ctest --test-dir build/portable -C Release --output-on-failure
```

The convenience script also supports `python3 build.py -t`: it executes portable
core/C99 tests, applicable native Linux tests, examples and generator tests.
Pytest is required for generator qualification. Canonical checks are available
through `tools/build.sh help`.

An independently installed consumer uses:

```cmake
find_package(aether_core 0.1 CONFIG REQUIRED)
target_link_libraries(application PRIVATE aether::core)
```

A capacity-one local channel is sufficient:

```cpp
#include <aether/core/channel.hpp>

int main()
{
    aether::core::message_slot storage[1];
    aether::core::channel channel(storage);
    const std::uint8_t input[]{1, 2, 3};
    const auto generation = channel.generation();
    if (channel.send(generation, 7, input) != aether::core::error::ok)
        return 1;
    std::uint8_t output[3]{};
    const auto received = channel.receive(generation, output);
    return received.status == aether::core::error::ok && received.size == 3 ? 0 : 2;
}
```

The caller serializes access to this local channel. Concurrent/process transport
uses the corresponding platform adapter and its documented memory-order contract.

## Communication model

| Building block | Responsibility |
|---|---|
| [Channels](core/README.md) | Complete bounded publication, explicit rejection, generations and drain/close |
| [Endpoints](core/ENDPOINTS.md) | Registration, platform authorization and coalesced native readiness |
| [Asynchronous RPC](core/RPC.md) | Bounded pending/completion storage, correlation, cancellation, deadlines and late responses |
| [Optional blocking calls](core/BLOCKING.md) | Explicit wait driver and deadline; forbidden contexts reject before publication |
| [Ownership](core/OWNERSHIP.md) | Read-only borrowing, exclusive transfer, generation-aware leases and quiescent borrower recovery |
| [Subscriptions](core/PUBSUB.md) | Brokerless per-subscriber delivery, independent backpressure and descriptor-only fan-out |
| [Wire protocol](protocol/README.md) | Shared C99 little-endian framing, CRC, negotiation and bounded stream recovery |
| [Portable firmware runtime](aether-lite/portable/README.md) | Independent C99 contexts, handlers, notifications and checked lifecycle |

Small local messages do not require wire framing. Large acquisition buffers use
resource identities, offsets and leases rather than process-local pointers.
The platform supplies memory, protection, authorization, clocks, waiting and
native notification mechanisms. Aether does not schedule tasks, program an MPU,
implement USB controllers or provide a network stack.

[Elysium's integration contract](docs/ELYSIUM_INTEGRATION.md) keeps privileged
mechanisms and direct native paths in the OS, with no circular dependency.

## Native IPC and embedded targets

The optional [Linux IPC adapter](transports/linux_ipc/README.md) provides resumable
connection establishment, shared lanes, native wake handles, explicit wake
batching, peer cleanup and reconnect. It creates no receiver thread:

```sh
tools/build.sh native
```

The [shared-region package](transports/shared_memory/README.md) also works without
the connection adapter or the core. Its executed interprocess ABI is Linux with
compatible compiler/atomic representation; a development build for another OS
is not qualification of that platform.

Actual execution evidence exists for Cortex-M0 firmware and the kernels in
[FreeRTOS](integrations/freertos/README.md),
[ThreadX](integrations/threadx/README.md) and
[Zephyr](integrations/zephyr/README.md). These runs use emulators or a native
kernel simulator, not physical MCU timing. AArch64 core/C99 tests execute under
QEMU user-mode emulation. New macOS/Windows native paths remain in development;
legacy platform support does not establish their acceptance.

## Typed contracts

The evolved IDL compiler provides checked portable `core_cpp`, `core_c` and
`core_python` backends. Schemas have explicit service/method/event identities,
exact versions, bounded arrays and maximum encoded sizes. C++ clients are
asynchronous; C99 handlers and Python clients use the same portable framing.

```sh
python3 -m tools.ipcgen tools/ipcgen/test/fixtures/core/events.idl \
  --backend core_cpp --service-id 42 --schema-version 3 --outdir build/generated
```

See the [IDL guide](doc/core-idl.md) for syntax, compatibility, status ranges,
transport routing and unsupported constructs. Generated C++/C99/Python contracts
are exercised together, including negotiated sessions and notifications.

## Qualification and packages

```sh
tools/build.sh clang
tools/build.sh sanitizers
tools/build.sh tsan
tools/build.sh noalloc
tools/build.sh consume
tools/build.sh daq 8 HEAD
```

The DAQ command builds an exact committed archive and extracted SDK, then runs
five processes at configured 160 KiB/s with repeated 2.5-second storage stalls,
asynchronous RPC and shared-buffer lease accounting. Eight seconds is a smoke
test, not endurance acceptance. [Campaign details](qualification/daq/README.md)
and [measured costs](docs/PERFORMANCE.md) state the conditions and limits.

[SDK packaging](doc/SDK_PACKAGES.md) separates core/wire, C99 firmware,
standalone shared memory, native Linux IPC/C, byte streams, Python integration
and IDL tooling. [ARM SDKs](doc/ARM_SDK.md) have separate architecture profiles. Exact-commit package
consumers run from extracted archives. [Release gates](docs/RELEASE_READINESS.md)
and [integrated acceptance](docs/INTEGRATED_ACCEPTANCE.md) keep local qualification,
qualified dependency integration and publication authorization distinct.

The obsolete runtime and emitters are retained in Git history only. The
[2.0 migration guide](doc/MIGRATION_RUNTIME_2.md) describes the API/wire transition.
The runtime has no mandatory ecosystem dependency.
Historical conceptual illustrations remain available in [doc/diagrams](doc/diagrams);
the current module contracts above define the supported APIs and lifetimes.

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md), the
[coding standard](docs/CODING_STANDARD.md) and
[engineering journal](docs/ENGINEERING_STATUS.md). Keep results and limitations
specific to the tested revision and environment. Aether retains its existing
[MIT license](LICENSE), authorship and Git history.

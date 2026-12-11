# Aether in five minutes

Aether separates bounded communication from execution. Your application owns
storage, drives progress and chooses when to wait. The independent C++20 core
creates no thread, queue storage, allocator, timer service or scheduler.

From the repository root:

```sh
python3 build.py
python3 build.py -t
tools/build.sh examples
```

The default builds the portable runtime without ecosystem submodules. On Linux,
the test helper also exercises native transport and byte-stream fixtures. Physical
serial hardware is not used. The generator tests require pytest. Platform-specific
checks reject unsupported configurations rather than pretending to execute them.

## A bounded message

```cpp
#include <aether/core/channel.hpp>

int main()
{
    aether::core::message_slot storage[4];
    aether::core::channel channel(storage);
    const unsigned char data[]{1, 2, 3};
    const auto generation = channel.generation();
    if (channel.send(generation, 42, data) != aether::core::error::ok) return 1;
    unsigned char output[64]{};
    const auto message = channel.receive(generation, output);
    if (message.status != aether::core::error::ok || message.size != 3) return 2;
    return channel.close(generation) == aether::core::error::ok ? 0 : 3;
}
```

This channel is serialized and process-local. It copies at most 64 bytes into a
caller-owned slot; a full queue rejects the new message. It does not silently drop
old data. A closed channel retains accepted messages until drained. Reopening
advances generation so stale identities cannot access the new session.

## Build against an installed package

```sh
cmake -S core -B /tmp/aether-core -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-core --parallel 2
ctest --test-dir /tmp/aether-core --output-on-failure
cmake --install /tmp/aether-core --prefix /tmp/aether-sdk
```

In a separate consumer directory, use this CMake file with the preceding program
saved as `main.cpp`:

```cmake
cmake_minimum_required(VERSION 3.20)
project(my_consumer LANGUAGES CXX)
find_package(aether_core 0.1 CONFIG REQUIRED)
add_executable(my_consumer main.cpp)
target_link_libraries(my_consumer PRIVATE aether::core)
```

Configure with `-DCMAKE_PREFIX_PATH=/tmp/aether-sdk`. The imported target supplies
C++20 and the matching C99 wire dependency. For distributable archives and exact
source provenance, follow [SDK packages](SDK_PACKAGES.md).

## Choose the next layer

- [Async RPC](../core/RPC.md): bounded pending storage, correlation, explicit
  cancellation/expiry and terminal collection; no receiver thread.
- [Subscriptions](../core/PUBSUB.md) and [ownership](../core/OWNERSHIP.md): separate
  consumer backpressure, shared descriptors and explicit read-only leases.
- [Linux IPC](../transports/linux_ipc/README.md): actual processes, resumable local
  setup, shared lanes and native readiness handles.
- [Byte streams](../transports/byte_stream/README.md): partial read/write progress,
  C99 interoperation and optional Linux serial-device configuration.
- [Portable IDL](core-idl.md): typed C++20, C99 and Python contracts with bounded
  arrays/text, IEEE754 fields and explicit schema identities.

Read the [capability matrix](../docs/CAPABILITIES.md) before selecting a platform.
A passing host example is not evidence of physical-board or final integrated
release qualification.

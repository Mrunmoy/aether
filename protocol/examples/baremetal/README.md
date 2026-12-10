# Pure-C Cortex-M0 protocol firmware

This example builds the public `aether/wire.h` and `aether/stream.h` APIs with
only a C compiler and executes them on QEMU's `microbit` Cortex-M0 machine.
It links the shared C99 protocol implementation, minimal compiler-required byte
operations and libgcc integer helpers. No C++ compiler or runtime, heap, operating
system or hardware UART/USB driver is required.

## Run

Put `arm-none-eabi-*` and `qemu-system-arm` on PATH, then run:

```sh
protocol/examples/baremetal/run.sh
```

`AETHER_C99_BAREMETAL_BUILD_DIR` selects an isolated output directory. The runner
requires all tools, builds a C-only CMake project, executes QEMU with a 20-second
timeout and requires both successful process exit and the firmware pass marker.
It records the image size, SHA-256, defined/undefined symbols and execution log.
Unexpected allocation/C++ runtime entry points, undefined symbols or a C++
compiler entry in the build cache fail qualification. These checks are link and
build evidence; stack high-water and runtime allocation interception are not
measured by this example.

A manual C-only build is also supported:

```sh
cmake -S protocol/examples/baremetal -B build/c99-firmware \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/protocol/examples/baremetal/toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build/c99-firmware
```

## Executed checks

- Decode the independent literal golden envelope from the wire specification and
  encode exactly the same bytes, including its CRC.
- Reject an undersized output without changing any destination byte.
- Feed fragmented input into two independent caller-owned stream contexts,
  interleaving a partial frame with another context's complete frame.
- Keep a ready frame stable under backpressure and prove resetting one context
  does not affect the other.
- Reject CRC corruption, recover the subsequent valid frame and reset abandoned
  partial input before accepting a fresh frame.

All protocol contexts, payloads and working buffers use caller-owned stack or
constant storage. The C99 source uses GCC ARM assembly extensions only for the
vector table and semihosting startup/exit mechanism. No C++ source is compiled.
The memory layout models 256 KiB flash and 16 KiB RAM and derives from Aether's
existing `core/examples/baremetal` fixture. The C byte-operation implementation
adapts that fixture's compiler support routines; no allocator was introduced.

The recorded development run used ARM Embedded GCC 12.3.rel1 and QEMU 8.2.7.
It is actual emulator execution, not physical-board or RTOS qualification.
Semihosting supplies diagnostics and exit status. This is not production board
startup code, has no application interrupt handlers and must not be flashed onto
reserved hardware. It does not measure physical timing or serial/USB hardware.
Rerun after the final source commit for release-candidate acceptance.

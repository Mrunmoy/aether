# Cortex-M0 freestanding smoke firmware

`tools/build.sh emulate` builds and executes this image on QEMU's `microbit`
machine. Put qualified `arm-none-eabi-*` and `qemu-system-arm` tools on PATH.
The runner fails for missing tools, compile errors, nonzero firmware status or
a 20-second timeout. It prints the image size and SHA-256 after success.

The image uses the public channel and wire APIs, checks capacity-one exhaustion,
payload delivery, encoding/decoding, close/reopen and stale generation rejection.
It uses no heap, OS, scheduler or C++ runtime initialization. The firmware
provides the compiler-required byte-copy/set operations and links libgcc for
integer helpers; these are not allocators or hardware drivers.

The linker layout models 256 KiB flash and 16 KiB RAM. Startup initializes data
and BSS, then runs the checks. Semihosting reports terminal success/failure to
QEMU. This image is an emulator test, not production board startup code. It has
no interrupt handlers or peripheral setup and must not be flashed onto a board.

No physical latency, RTOS execution, native wakeup or shared-memory protection
qualification follows from this smoke test.

#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
out="${AETHER_C99_BAREMETAL_BUILD_DIR:-$root/build/protocol-baremetal}"
for tool in cmake arm-none-eabi-gcc arm-none-eabi-size arm-none-eabi-nm qemu-system-arm timeout sha256sum; do
    command -v "$tool" >/dev/null
done
cmake -S "$here" -B "$out" -DCMAKE_TOOLCHAIN_FILE="$here/toolchain.cmake" -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build "$out" -j "${AETHER_JOBS:-2}"
timeout 20 qemu-system-arm -M microbit -nographic -semihosting-config enable=on,target=native \
    -kernel "$out/aether_c99_baremetal" > "$out/run.log" 2>&1
cat "$out/run.log"
if ! grep -qF 'AETHER C99 BAREMETAL PASS' "$out/run.log"; then
    printf 'Missing firmware pass marker\n' >&2
    exit 1
fi
arm-none-eabi-nm "$out/aether_c99_baremetal" > "$out/symbols.txt"
arm-none-eabi-nm -u "$out/aether_c99_baremetal" > "$out/undefined.txt"
if [[ -s "$out/undefined.txt" ]]; then
    cat "$out/undefined.txt" >&2
    exit 1
fi
if grep -E ' (_Z|__cxa_|__gxx_|__aeabi_atexit|__aeabi_unwind_cpp|_?(malloc|calloc|realloc|free|sbrk)(_r)?$)' "$out/symbols.txt"; then
    printf 'Unexpected C++ runtime or allocation symbol\n' >&2
    exit 1
fi
if grep -q 'CMAKE_CXX_COMPILER:' "$out/CMakeCache.txt"; then
    printf 'Unexpected C++ compiler configuration\n' >&2
    exit 1
fi
arm-none-eabi-size "$out/aether_c99_baremetal" | tee "$out/size.txt"
sha256sum "$out/aether_c99_baremetal" | tee "$out/firmware.sha256"
printf 'Pure-C protocol firmware passed in Cortex-M0 QEMU; no physical qualification implied.\n'

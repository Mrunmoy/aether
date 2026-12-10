#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="${AETHER_FREERTOS_BUILD_DIR:-$root/build/freertos}"
revision="${FREERTOS_KERNEL_REVISION:-6cd736cfeb90ad31223c3c74eb17be6c454863f8}"
: "${FREERTOS_KERNEL_REPO:?Set FREERTOS_KERNEL_REPO to a local FreeRTOS-Kernel Git repository}"
for tool in git tar cmake arm-none-eabi-g++ arm-none-eabi-size arm-none-eabi-nm qemu-system-arm timeout sha256sum; do
    command -v "$tool" >/dev/null
done
mkdir -p "$out"
out="$(cd "$out" && pwd)"
resolved="$(git -C "$FREERTOS_KERNEL_REPO" rev-parse "$revision^{commit}")"
snapshot="$(mktemp -d "$out/kernel.XXXXXX")"
trap 'rm -rf -- "$snapshot"' EXIT
git -C "$FREERTOS_KERNEL_REPO" archive "$resolved" > "$out/kernel.tar"
tar -xf "$out/kernel.tar" -C "$snapshot"
printf '%s\n' "$resolved" > "$out/kernel-revision.txt"
sha256sum "$out/kernel.tar" > "$out/kernel-archive.sha256"
cmake -S "$here" -B "$out/firmware" \
    -DCMAKE_TOOLCHAIN_FILE="$here/toolchain.cmake" \
    -DFREERTOS_KERNEL_DIR="$snapshot" -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build "$out/firmware" -j "${AETHER_JOBS:-2}"
timeout 30 qemu-system-arm -M mps2-an385 -nographic \
    -semihosting-config enable=on,target=native -monitor none \
    -kernel "$out/firmware/aether_freertos" > "$out/run.log" 2>&1
cat "$out/run.log"
if ! grep -qF 'AETHER FREERTOS RUNTIME PASS' "$out/run.log"; then
    printf 'Missing firmware pass marker\n' >&2
    exit 1
fi
arm-none-eabi-size "$out/firmware/aether_freertos" | tee "$out/size.txt"
arm-none-eabi-nm -C "$out/firmware/aether_freertos" > "$out/symbols.txt"
if grep -E ' (malloc|calloc|realloc|free|pvPortMalloc|vPortFree|_sbrk|operator new|operator delete)(\(|$)' "$out/symbols.txt"; then
    printf 'Unexpected allocation symbol in static-allocation firmware\n' >&2
    exit 1
fi
sha256sum "$out/firmware/aether_freertos" | tee "$out/firmware.sha256"
printf 'Actual FreeRTOS kernel QEMU execution passed; kernel %s\n' "$resolved"

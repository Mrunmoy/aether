#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="${AETHER_THREADX_BUILD_DIR:-$root/build/threadx}"
revision="${THREADX_REVISION:-4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae}"
: "${THREADX_REPO:?Set THREADX_REPO to a local ThreadX Git repository}"
for tool in git tar cmake timeout sha256sum size; do
    command -v "$tool" >/dev/null
done
mkdir -p "$out"
out="$(cd "$out" && pwd)"
resolved="$(git -C "$THREADX_REPO" rev-parse "$revision^{commit}")"
snapshot="$(mktemp -d "$out/kernel.XXXXXX")"
trap 'rm -rf -- "$snapshot"' EXIT
# Archive only the kernel/build/license inputs. Upstream test trees contain
# unrelated absolute symlinks and are not inputs to this simulator target.
git -C "$THREADX_REPO" archive "$resolved" CMakeLists.txt common ports/linux/gnu \
    utility/rtos_compatibility_layers/FreeRTOS LICENSE.txt > "$out/kernel.tar"
tar -xf "$out/kernel.tar" -C "$snapshot"
printf '%s\n' "$resolved" > "$out/kernel-revision.txt"
sha256sum "$out/kernel.tar" > "$out/kernel-archive.sha256"
cmake -S "$here" -B "$out/runtime" -DTHREADX_DIR="$snapshot" -DCMAKE_BUILD_TYPE=Release
cmake --build "$out/runtime" -j "${AETHER_JOBS:-2}"
timeout 30 "$out/runtime/aether_threadx" > "$out/run.log" 2>&1
cat "$out/run.log"
if ! grep -qF 'AETHER THREADX RUNTIME PASS' "$out/run.log"; then
    printf 'Missing runtime pass marker\n' >&2
    exit 1
fi
size "$out/runtime/aether_threadx" | tee "$out/size.txt"
sha256sum "$out/runtime/aether_threadx" | tee "$out/runtime.sha256"
printf 'Actual ThreadX Linux simulator execution passed; kernel %s\n' "$resolved"

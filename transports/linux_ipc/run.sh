#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
source_dir="$(cd "$(dirname "$0")" && pwd)"
: "${AETHER_LINUX_IPC_PREFIX:?Set AETHER_LINUX_IPC_PREFIX to installed core and shared-memory packages}"
build_dir="${AETHER_LINUX_IPC_BUILD_DIR:-$source_dir/../../build/linux-ipc}"
cmake -S "$source_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$AETHER_LINUX_IPC_PREFIX"
cmake --build "$build_dir" --parallel "${AETHER_JOBS:-2}"
ctest --test-dir "$build_dir" --output-on-failure

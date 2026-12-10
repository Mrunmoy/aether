#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
source_dir="$(cd "$(dirname "$0")" && pwd)"
: "${AETHER_HOSTED_IPC_PREFIX:?Set AETHER_HOSTED_IPC_PREFIX to target-platform core/shared-memory packages}"
build_dir="${AETHER_HOSTED_IPC_BUILD_DIR:-$source_dir/../../build/hosted-ipc}"
cmake -S "$source_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$AETHER_HOSTED_IPC_PREFIX" \
    -DAETHER_HOSTED_IPC_UNQUALIFIED_PLATFORM="${AETHER_HOSTED_IPC_UNQUALIFIED_PLATFORM:-OFF}" \
    -DAETHER_HOSTED_IPC_POSIX_TEST="${AETHER_HOSTED_IPC_POSIX_TEST:-OFF}"
cmake --build "$build_dir" --config Release --parallel "${AETHER_JOBS:-2}"
ctest --test-dir "$build_dir" -C Release --output-on-failure

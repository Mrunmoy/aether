#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(git -C "$here" rev-parse --show-toplevel)
revision=HEAD
selected=0
development=0
samples=500
seed=20261210
output=""
while (($#)); do
    case "$1" in
        --development) development=1; shift ;;
        --revision|--samples|--seed|--output)
            (($# >= 2)) || exit 2
            case "$1" in
                --revision) revision=$2; selected=1 ;;
                --samples) samples=$2 ;;
                --seed) seed=$2 ;;
                --output) output=$2 ;;
            esac
            shift 2 ;;
        *) printf 'Usage: %s [--revision COMMIT|--development] [--samples 16..4096] [--seed N] --output NEWDIR\n' "$0" >&2; exit 2 ;;
    esac
done
[[ "$samples" =~ ^[0-9]+$ && "$seed" =~ ^[0-9]+$ ]] || exit 2
((development == 0 || selected == 0)) || exit 2
[[ -n "$output" ]] || output="/tmp/aether-threadx-benchmark-$(date -u +%Y%m%dT%H%M%SZ)-$$"
mkdir -- "$output"
output=$(CDPATH= cd -- "$output" && pwd -P)
case "$output/" in "$repo/core/"*|"$repo/protocol/"*|"$repo/benchmarks/rtos/"*) exit 2 ;; esac
commit=$(git -C "$repo" rev-parse --verify --end-of-options "$revision^{commit}")
kernel_repo=${THREADX_REPO:-/home/mrumoy/sandbox/embedded/rtos/threadx}
kernel_revision=4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae
[[ "$(git -C "$kernel_repo" rev-parse "$kernel_revision^{commit}")" == "$kernel_revision" ]]
manifest="$output/manifest.txt"
{
    printf 'aether_base_revision=%s\nthreadx_revision=%s\n' "$commit" "$kernel_revision"
    printf 'samples_per_mode=%s\nseed=%s\nwarmup_per_mode=64\n' "$samples" "$seed"
    printf 'commit_pinned=%s\nplatform=%s\nstarted_utc=%s\n' "$((1-development))" "$(uname -srm)" "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
} > "$manifest"
trap 'exit_code=$?; printf "runner_exit_code=%s\nfinished_utc=%s\n" "$exit_code" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$manifest"' EXIT
if ((development)); then
    tar -C "$repo" -cf "$output/aether.tar" LICENSE core protocol benchmarks/rtos
else
    git -C "$repo" archive "$commit" LICENSE core protocol benchmarks/rtos > "$output/aether.tar"
fi
git -C "$kernel_repo" archive "$kernel_revision" CMakeLists.txt common ports/linux/gnu utility/rtos_compatibility_layers/FreeRTOS LICENSE.txt > "$output/threadx.tar"
mkdir "$output/source" "$output/kernel"
tar -xf "$output/aether.tar" -C "$output/source"
tar -xf "$output/threadx.tar" -C "$output/kernel"
sha256sum "$output/aether.tar" "$output/threadx.tar" > "$output/source.sha256"
cmake -S "$output/source/benchmarks/rtos" -B "$output/build" -DTHREADX_DIR="$output/kernel" -DCMAKE_BUILD_TYPE=Release > "$output/configure.log" 2>&1
cmake --build "$output/build" -j2 > "$output/build.log" 2>&1
binary="$output/build/aether_threadx_benchmark"
sha256sum "$binary" > "$output/binary.sha256"
size "$binary" > "$output/size.txt"
timeout 120 "$binary" "$samples" "$seed" "$output" > "$output/run.log" 2>&1
rg -q '^AETHER THREADX BENCHMARK PASS$' "$output/run.log"
python3 "$output/source/benchmarks/rtos/verify.py" "$output"
cat "$output/summary.json"
printf 'Evidence directory: %s\n' "$output"

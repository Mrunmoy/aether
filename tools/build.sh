#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
root_dir="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root_dir"
operation="${1:-help}"
run_host() {
    local mode="$1"
    shift
    local configuration=Release
    case "$mode" in debug|sanitizers|tsan) configuration=Debug ;; esac
    cmake -S . -B "build/core-$mode" -DAETHER_CORE_ONLY=ON "$@"
    cmake --build "build/core-$mode" --config "$configuration" -j "${AETHER_JOBS:-2}"
    ctest --test-dir "build/core-$mode" -C "$configuration" --output-on-failure
}
run_executable() {
    local directory="$1" name="$2" configuration="$3" candidate
    for candidate in "$directory/$configuration/$name.exe" "$directory/$configuration/$name" \
        "$directory/$name.exe" "$directory/$name"; do
        if [[ -f "$candidate" ]]; then "$candidate"; return; fi
    done
    printf 'Built executable not found: %s/%s\n' "$directory" "$name" >&2
    return 1
}
case "$operation" in
    debug) run_host debug -DCMAKE_BUILD_TYPE=Debug ;;
    release) run_host release -DCMAKE_BUILD_TYPE=Release ;;
    sanitizers)
        run_host sanitizers -DCMAKE_BUILD_TYPE=Debug \
            '-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
            '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
            '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined' ;;
    benchmark)
        benchmark_mode="${2:-inline}"
        case "$benchmark_mode" in
            ipc) python3 "$root_dir/benchmarks/ipc/run.py" "${@:3}" ;;
            threadx) "$root_dir/benchmarks/rtos/run.sh" "${@:3}" ;;
            inline)
                cmake -S . -B build/core-benchmark -DAETHER_CORE_ONLY=ON \
                    -DAETHER_CORE_BUILD_TESTS=OFF -DAETHER_CORE_BUILD_BENCHMARKS=ON \
                    -DCMAKE_BUILD_TYPE=Release >&2
                cmake --build build/core-benchmark --config Release -j "${AETHER_JOBS:-2}" >&2
                run_executable build/core-benchmark/core aether_core_benchmark Release ;;
            *) printf 'Unknown benchmark: %s\n' "$benchmark_mode" >&2; exit 2 ;;
        esac ;;
    zephyr) "$root_dir/integrations/zephyr/run.sh" ;;
    threadx) "$root_dir/integrations/threadx/run.sh" ;;
    freertos) "$root_dir/integrations/freertos/run.sh" ;;
    noalloc) run_host noalloc -DCMAKE_BUILD_TYPE=Release -DAETHER_CORE_DETECT_ALLOCATIONS=ON ;;
    examples)
        run_host examples -DCMAKE_BUILD_TYPE=Release -DAETHER_CORE_BUILD_EXAMPLES=ON -DAETHER_BUILD_LITE_CORE=ON
        stage_dir="$(mktemp -d)"
        trap 'rm -rf "$stage_dir"' EXIT
        cmake --install build/core-examples --config Release --prefix "$stage_dir/install"
        cmake -S tools/ipcgen -B "$stage_dir/tooling"
        cmake --install "$stage_dir/tooling" --prefix "$stage_dir/install"
        tar -czf "$stage_dir/sdk.tar.gz" -C "$stage_dir/install" .
        mkdir "$stage_dir/extracted"
        tar -xzf "$stage_dir/sdk.tar.gz" -C "$stage_dir/extracted"
        cmake -S examples -B "$stage_dir/examples" -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_PREFIX_PATH="$stage_dir/extracted"
        cmake --build "$stage_dir/examples" --config Release -j "${AETHER_JOBS:-2}"
        ctest --test-dir "$stage_dir/examples" -C Release --output-on-failure --no-tests=error ;;
    package-arm) python3 "$root_dir/tools/package_arm.py" "${@:2}" ;;
    ipc) run_host ipc -DCMAKE_BUILD_TYPE=Release -DAETHER_BUILD_SHARED_MEMORY=ON ;;
    native) run_host native -DCMAKE_BUILD_TYPE=Release -DAETHER_BUILD_LINUX_IPC=ON -DAETHER_BUILD_LINUX_SERVICE=ON -DAETHER_BUILD_HOSTED_C=ON ;;
    byte-stream) run_host byte-stream -DCMAKE_BUILD_TYPE=Release -DAETHER_BUILD_BYTE_STREAM=ON ;;
    hosted)
        hosted_options=(-DAETHER_BUILD_HOSTED_IPC=ON -DAETHER_SHARED_MEMORY_TESTS=OFF)
        if [[ "$(uname -s)" == Linux ]]; then
            hosted_options+=(-DAETHER_HOSTED_IPC_POSIX_TEST=ON)
        else
            hosted_options+=(-DAETHER_HOSTED_IPC_UNQUALIFIED_PLATFORM=ON -DAETHER_SHARED_MEMORY_UNQUALIFIED_PLATFORM=ON)
        fi
        run_host hosted -DCMAKE_BUILD_TYPE=Release "${hosted_options[@]}" ;;
    daq) "$root_dir/qualification/daq/run.sh" "${2:-8}" "${3:-HEAD}" ;;
    soak)
        campaign="${2:-}"
        duration="${3:-10}"
        revision="${4:-HEAD}"
        if (( $# > 4 )) || [[ ! "$duration" =~ ^[0-9]{1,5}$ ]] ||
            (( 10#$duration < 1 || 10#$duration > 28800 )); then
            printf 'Usage: tools/build.sh soak shared|rpc|lifecycle|stream|daq [seconds:1..28800] [revision]\n' >&2
            exit 2
        fi
        duration=$((10#$duration))
        case "$campaign" in
            shared|rpc|lifecycle)
                "$root_dir/qualification/processes/run.sh" --mode "$campaign" \
                    --seconds "$duration" --revision "$revision" --seed 20261210 ;;
            stream)
                nice -n 10 "$root_dir/qualification/stream/run.sh" \
                    --seconds "$duration" --revision "$revision" --seed 20261210 ;;
            daq) "$root_dir/qualification/daq/run.sh" "$duration" "$revision" ;;
            *) printf 'Unknown campaign: %s\n' "$campaign" >&2; exit 2 ;;
        esac ;;

    tsan)
        tsan_compiler="${AETHER_TSAN_CXX:-}"
        if [[ -z "$tsan_compiler" ]]; then
            if command -v clang++-20 >/dev/null; then tsan_compiler=clang++-20; else tsan_compiler=clang++; fi
        fi
        tsan_flags='-fsanitize=thread -fno-omit-frame-pointer'
        if [[ "$(uname -s)" == Linux ]] && command -v g++ >/dev/null; then
            tsan_help="$("$tsan_compiler" --help)"
            if [[ "$tsan_help" == *--gcc-install-dir* ]]; then
                tsan_flags+=" --gcc-install-dir=$(dirname "$(g++ -print-libgcc-file-name)")"
            fi
        fi
        run_host tsan -DCMAKE_BUILD_TYPE=Debug \
            -DAETHER_BUILD_SHARED_MEMORY=ON \
            -DCMAKE_CXX_COMPILER="$tsan_compiler" \
            -DCMAKE_C_COMPILER="${AETHER_TSAN_CC:-${tsan_compiler/clang++/clang}}" \
            '-DCMAKE_C_FLAGS=-fsanitize=thread -fno-omit-frame-pointer' \
            "-DCMAKE_CXX_FLAGS=$tsan_flags" \
            '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread' ;;
    clang)
        clang_compiler="${AETHER_CLANG_CXX:-}"
        if [[ -z "$clang_compiler" ]]; then
            if command -v clang++-20 >/dev/null; then clang_compiler=clang++-20; else clang_compiler=clang++; fi
        fi
        clang_options=()
        if [[ -n "${AETHER_CLANG_FLAGS:-}" ]]; then
            clang_options+=("-DCMAKE_CXX_FLAGS=$AETHER_CLANG_FLAGS")
        elif [[ "$(uname -s)" == Linux ]] && command -v g++ >/dev/null; then
            clang_help="$("$clang_compiler" --help)"
            if [[ "$clang_help" == *--gcc-install-dir* ]]; then
                gcc_install_dir="$(dirname "$(g++ -print-libgcc-file-name)")"
                clang_options+=("-DCMAKE_CXX_FLAGS=--gcc-install-dir=$gcc_install_dir")
            fi
        fi
        run_host clang -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$clang_compiler" \
            -DCMAKE_C_COMPILER="${AETHER_CLANG_CC:-${clang_compiler/clang++/clang}}" "${clang_options[@]}" ;;
    codegen) PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/ipcgen/test/ -q ;;
    python)
        if [[ "$(uname -s)" != Linux ]]; then
            printf 'Python stream native qualification currently requires Linux PTY/socketpair support.\n' >&2
            exit 2
        fi
        PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/aether_stream/tests/ -q ;;
    arm64)
        cmake -S . -B build/core-arm64 -DAETHER_CORE_ONLY=ON \
            -DAETHER_BUILD_LITE_CORE=ON -DAETHER_CORE_BUILD_EXAMPLES=ON \
            -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_TOOLCHAIN_FILE="$root_dir/cmake/toolchains/aarch64-linux-gnu.cmake"
        cmake --build build/core-arm64 -j "${AETHER_JOBS:-2}"
        ctest --test-dir build/core-arm64 --output-on-failure --timeout 60 ;;
    arm)
        command -v arm-none-eabi-g++ >/dev/null
        for cpu in cortex-m0 cortex-m0plus cortex-m4 cortex-m7 cortex-a9; do
            cmake -S . -B "build/core-$cpu" -DAETHER_CORE_ONLY=ON \
                -DAETHER_CORE_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=MinSizeRel \
                -DCMAKE_TOOLCHAIN_FILE="$root_dir/cmake/toolchains/arm-none-eabi.cmake" \
                -DAETHER_ARM_CPU="$cpu"
            cmake --build "build/core-$cpu" -j "${AETHER_JOBS:-2}"
            arm-none-eabi-size "build/core-$cpu/core/libaether_core.a"
            arm-none-eabi-nm -u "build/core-$cpu/core/libaether_core.a"
        done ;;
    emulate)
        command -v qemu-system-arm >/dev/null
        command -v timeout >/dev/null
        "$0" arm
        arm-none-eabi-g++ -std=c++20 -mcpu=cortex-m0 -mthumb -Os \
            -ffreestanding -fno-exceptions -fno-rtti -fno-threadsafe-statics -nostdlib \
            -Icore/include core/examples/baremetal/smoke.cpp \
            core/examples/baremetal/runtime.cpp build/core-cortex-m0/core/libaether_core.a \
            build/core-cortex-m0/core/protocol/libaether_wire.a \
            -Wl,-T,core/examples/baremetal/microbit.ld \
            -Wl,-Map,build/core-cortex-m0/smoke.map -lgcc \
            -o build/core-cortex-m0/smoke.elf
        timeout 20 qemu-system-arm -M microbit -nographic \
            -semihosting-config enable=on,target=native -kernel build/core-cortex-m0/smoke.elf
        arm-none-eabi-size build/core-cortex-m0/smoke.elf
        sha256sum build/core-cortex-m0/smoke.elf
        printf 'Cortex-M0 QEMU firmware smoke passed (not physical execution).\n' ;;
    consume)
        "$0" release
        stage_dir="$(mktemp -d)"
        trap 'rm -rf "$stage_dir"' EXIT
        cmake --install build/core-release --config Release --prefix "$stage_dir/install"
        tar -czf "$stage_dir/core.tar.gz" -C "$stage_dir/install" .
        mkdir "$stage_dir/extracted"
        tar -xzf "$stage_dir/core.tar.gz" -C "$stage_dir/extracted"
        cp -R core/examples/consume "$stage_dir/consumer"
        cmake -S "$stage_dir/consumer" -B "$stage_dir/build" \
            -DCMAKE_PREFIX_PATH="$stage_dir/extracted"
        cmake --build "$stage_dir/build" --config Release -j "${AETHER_JOBS:-2}"
        run_executable "$stage_dir/build" consumer Release ;;
    format|format-fix)
        command -v clang-format >/dev/null
        if [[ "$operation" == format ]]; then
            git ls-files -z -- '*.cpp' '*.hpp' '*.c' '*.h' | xargs -0 clang-format --dry-run --Werror
        else
            git ls-files -z -- '*.cpp' '*.hpp' '*.c' '*.h' | xargs -0 clang-format -i
        fi ;;
    clean) rm -rf build/core-* ;;
    all|validate)
        "$0" debug
        "$0" release
        "$0" clang
        "$0" sanitizers
        "$0" consume
        "$0" format ;;
    help|-h|--help)
        cat <<'HELP'
Usage: tools/build.sh OPERATION
Current independent-core operations:
  debug release sanitizers tsan clang arm arm64 package-arm emulate freertos threadx zephyr consume examples ipc native byte-stream hosted daq noalloc benchmark codegen python format format-fix clean
  benchmark [inline|ipc|threadx]  Finite measurements; see benchmark READMEs for arguments
  all validate   Run available core qualification (not full release acceptance)
  help           Show this message
Independent runtime and generator checks: python3 build.py -t
ARM compiles the core for M0/M0+/M4/M7/A9 and prints footprint/dependencies.
Supply a qualified arm-none-eabi toolchain through PATH; no firmware execution
is claimed by arm. emulate runs the Cortex-M0 firmware smoke in QEMU microbit.
arm64 requires an AArch64 Linux C/C++ toolchain and qemu-aarch64 in PATH;
it executes core/C99 tests and the DAQ model in user-mode emulation.
soak shared|rpc|lifecycle|stream|daq [seconds:1..28800] [revision]
  Default: 10-second commit-pinned smoke. Request 28800 only after feature freeze.
  Each campaign preserves its own evidence directory; no duration is implied by build success.
HELP
        ;;
    *) printf 'Unsupported or not yet implemented operation: %s\n' "$operation" >&2; exit 2 ;;
esac

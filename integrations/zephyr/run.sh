#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="${AETHER_ZEPHYR_BUILD_DIR:-$root/build/zephyr}"
zephyr_revision="${ZEPHYR_REVISION:-4c6971ba90a3231092758d876d03f8d73b41554e}"
cmsis_revision="${CMSIS_REVISION:-512cc7e895e8491696b61f7ba8066b4a182569b8}"
cmsis6_revision="${CMSIS6_REVISION:-b2dfbe1a20bbd49c2d2c605073799671074bbb30}"
: "${ZEPHYR_REPO:?Set ZEPHYR_REPO to a local Zephyr Git repository}"
: "${CMSIS_REPO:?Set CMSIS_REPO to a local Zephyr CMSIS Git repository}"
: "${CMSIS6_REPO:?Set CMSIS6_REPO to a local Zephyr CMSIS_6 Git repository}"
: "${GNUARMEMB_TOOLCHAIN_PATH:?Set GNUARMEMB_TOOLCHAIN_PATH to a qualified ARM GCC toolchain}"
cmake_command="${AETHER_CMAKE:-cmake}"
python_command="${ZEPHYR_PYTHON:-python3}"
for tool in "$cmake_command" "$python_command" git tar dtc qemu-system-arm timeout sha256sum \
    "$GNUARMEMB_TOOLCHAIN_PATH/bin/arm-none-eabi-size"; do
    command -v "$tool" >/dev/null
done
python_command="$(command -v "$python_command")"
mkdir -p "$out"
out="$(cd "$out" && pwd)"
snapshot="$(mktemp -d "$out/inputs.XXXXXX")"
trap 'rm -rf -- "$snapshot"' EXIT
mkdir "$snapshot/zephyr" "$snapshot/cmsis" "$snapshot/cmsis_6"
zephyr_revision="$(git -C "$ZEPHYR_REPO" rev-parse "$zephyr_revision^{commit}")"
cmsis_revision="$(git -C "$CMSIS_REPO" rev-parse "$cmsis_revision^{commit}")"
cmsis6_revision="$(git -C "$CMSIS6_REPO" rev-parse "$cmsis6_revision^{commit}")"
git -C "$ZEPHYR_REPO" archive "$zephyr_revision" CMakeLists.txt Kconfig Kconfig.constants \
    Kconfig.zephyr LICENSE LICENSES README.license SDK_VERSION VERSION version.h.in west.yml \
    arch boards cmake drivers dts include kernel lib misc modules scripts share snippets soc \
    submanifests subsys > "$out/zephyr.tar"
git -C "$CMSIS_REPO" archive "$cmsis_revision" > "$out/cmsis.tar"
git -C "$CMSIS6_REPO" archive "$cmsis6_revision" > "$out/cmsis_6.tar"
tar -xf "$out/zephyr.tar" -C "$snapshot/zephyr"
tar -xf "$out/cmsis.tar" -C "$snapshot/cmsis"
tar -xf "$out/cmsis_6.tar" -C "$snapshot/cmsis_6"
printf 'zephyr %s\ncmsis %s\ncmsis_6 %s\n' "$zephyr_revision" "$cmsis_revision" \
    "$cmsis6_revision" > "$out/revisions.txt"
sha256sum "$out/zephyr.tar" "$out/cmsis.tar" "$out/cmsis_6.tar" > "$out/archives.sha256"
ZEPHYR_BASE="$snapshot/zephyr" ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb \
    PATH="$(dirname "$python_command"):$PATH" "$cmake_command" -S "$here" -B "$out/firmware" \
    -DBOARD=qemu_cortex_m3 -DBUILD_VERSION="$zephyr_revision" \
    -DPython3_EXECUTABLE="$python_command" -DDTC="$(command -v dtc)" \
    "-DZEPHYR_MODULES=$snapshot/cmsis;$snapshot/cmsis_6"
"$cmake_command" --build "$out/firmware" -j "${AETHER_JOBS:-2}"
timeout 30 qemu-system-arm -cpu cortex-m3 -machine lm3s6965evb -nographic \
    -semihosting-config enable=on,target=native -monitor none \
    -kernel "$out/firmware/zephyr/zephyr.elf" > "$out/run-raw.log" 2>&1
tr -d '\r' < "$out/run-raw.log" > "$out/run.log"
cat "$out/run.log"
if ! grep -qF 'AETHER ZEPHYR RUNTIME PASS' "$out/run.log"; then
    printf 'Missing firmware pass marker\n' >&2
    exit 1
fi
"$GNUARMEMB_TOOLCHAIN_PATH/bin/arm-none-eabi-size" "$out/firmware/zephyr/zephyr.elf" | tee "$out/size.txt"
sha256sum "$out/firmware/zephyr/zephyr.elf" | tee "$out/firmware.sha256"
printf 'Actual Zephyr kernel QEMU execution passed; kernel %s\n' "$zephyr_revision"

#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
seconds="${1:-8}"
revision="$(git -C "$root" rev-parse "${2:-HEAD}^{commit}")"
[[ "$seconds" =~ ^[0-9]+$ ]] && (( seconds >= 1 && seconds <= 28800 ))
output="${AETHER_DAQ_OUTPUT:-$(mktemp -d /tmp/aether-daq-qualified.XXXXXX)}"
mkdir -p "$output"
output="$(cd "$output" && pwd)"
if [[ -n "$(ls -A "$output")" ]]; then
    printf 'Output directory must be empty: %s\n' "$output" >&2
    exit 2
fi
printf 'revision=%s\nduration_seconds=%s\nstarted_utc=%s\n' "$revision" "$seconds" "$(date -u +%FT%TZ)" > "$output/configuration.txt"
uname -a >> "$output/configuration.txt"
"${CXX:-c++}" --version >> "$output/configuration.txt"
git -C "$root" archive --format=tar.gz "$revision" > "$output/source.tar.gz"
mkdir "$output/source" "$output/extracted"
tar -xzf "$output/source.tar.gz" -C "$output/source"
cmake -S "$output/source" -B "$output/sdk-build" -DAETHER_CORE_ONLY=ON \
    -DAETHER_BUILD_SHARED_MEMORY=ON -DAETHER_CORE_BUILD_TESTS=OFF \
    -DAETHER_SHARED_MEMORY_TESTS=OFF -DCMAKE_BUILD_TYPE=Release > "$output/build.log" 2>&1
cmake --build "$output/sdk-build" -j "${AETHER_JOBS:-2}" >> "$output/build.log" 2>&1
cmake --install "$output/sdk-build" --prefix "$output/sdk" >> "$output/build.log" 2>&1
# Install the generator from the SAME committed archive beside the runtimes.
# The campaign resolves only this extracted installed package, never source tools.
cmake -S "$output/source/tools/ipcgen" -B "$output/tooling-build" \
    -DCMAKE_BUILD_TYPE=Release >> "$output/build.log" 2>&1
cmake --install "$output/tooling-build" --prefix "$output/sdk" >> "$output/build.log" 2>&1
tar -czf "$output/sdk.tar.gz" -C "$output/sdk" .
tar -xzf "$output/sdk.tar.gz" -C "$output/extracted"
cmake -S "$output/source/qualification/daq" -B "$output/campaign-build" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$output/extracted" >> "$output/build.log" 2>&1
cmake --build "$output/campaign-build" -j "${AETHER_JOBS:-2}" >> "$output/build.log" 2>&1
sha256sum "$output/source.tar.gz" "$output/sdk.tar.gz" \
    "$output/campaign-build/aether_daq_campaign" \
    "$output/campaign-build/generated/"*_core.hpp \
    "$output/campaign-build/generated/"*_schema.json > "$output/SHA256SUMS"
set +e
nice -n 10 "$output/campaign-build/aether_daq_campaign" "$seconds" > "$output/run.log" 2>&1
result=$?
set -e
printf 'exit_status=%s\nfinished_utc=%s\n' "$result" "$(date -u +%FT%TZ)" >> "$output/configuration.txt"
cat "$output/run.log"
printf 'Evidence directory: %s\n' "$output"
exit "$result"

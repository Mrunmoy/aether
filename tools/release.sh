#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
root_dir="$(cd "$(dirname "$0")/.." && pwd)"
if [[ "${1:-help}" == help ]]; then
    exec python3 "$root_dir/tools/release_gate.py" --help
fi
exec python3 "$root_dir/tools/release_gate.py" "$@"

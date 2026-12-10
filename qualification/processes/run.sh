#!/usr/bin/env bash
set -euo pipefail

task_script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
task_repo=$(git -C "$task_script_dir" rev-parse --show-toplevel)
task_seconds=10
task_seed=1
task_mode=shared
task_pace=""
task_operations=0
task_revision=HEAD
task_development=0
task_revision_selected=0
task_output=""

usage()
{
    cat <<'USAGE'
Usage: qualification/processes/run.sh [--mode shared|rpc|lifecycle] [--seconds N] [--seed N] [--operations N] [--pace-us N]
       [--output NEW_DIRECTORY] [--revision COMMIT | --development]

Default: build an exact Git archive of HEAD, then run for 10 seconds.
--development snapshots current protocol/core/transport/campaign sources and
clearly marks the evidence NOT commit-pinned. Use it for pre-commit validation.
--operations stops early after N operations (0 means no operation limit).
This runner does not schedule or authorize an eight-hour release campaign.
USAGE
}

while (($#)); do
    case "$1" in
        --mode|--pace-us|--seconds|--seed|--operations|--output|--revision)
            if (($# < 2)); then usage >&2; exit 2; fi
            case "$1" in
                --mode) task_mode=$2 ;;
                --pace-us) task_pace=$2 ;;
                --seconds) task_seconds=$2 ;;
                --seed) task_seed=$2 ;;
                --operations) task_operations=$2 ;;
                --output) task_output=$2 ;;
                --revision) task_revision=$2; task_revision_selected=1 ;;
            esac
            shift 2
            ;;
        --development) task_development=1; shift ;;
        --help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
if [[ -z "$task_pace" ]]; then
    if [[ "$task_mode" == lifecycle ]]; then task_pace=1000000; else task_pace=1000; fi
fi
for task_numeric in "$task_seconds" "$task_seed" "$task_operations" "$task_pace"; do
    if [[ ! "$task_numeric" =~ ^[0-9]+$ ]]; then usage >&2; exit 2; fi
done
case "$task_mode" in shared|rpc|lifecycle) ;; *) usage >&2; exit 2 ;; esac
if ((task_development && task_revision_selected)); then
    printf '%s\n' '--development and --revision are mutually exclusive' >&2
    exit 2
fi
if [[ -z "$task_output" ]]; then
    task_output="/tmp/aether-process-$(date -u +%Y%m%dT%H%M%SZ)-$$"
fi
mkdir -- "$task_output"
task_output=$(CDPATH= cd -- "$task_output" && pwd -P)
case "$task_output/" in
    "$task_repo/protocol/"*|"$task_repo/core/"*|"$task_repo/transports/"*|"$task_repo/qualification/processes/"*)
        printf '%s\n' 'Output must be outside the source directories being archived' >&2
        exit 2
        ;;
esac
task_commit=$(git -C "$task_repo" rev-parse --verify --end-of-options "$task_revision^{commit}")
task_manifest="$task_output/manifest.txt"
{
    printf 'campaign=persistent_processes\nbase_revision=%s\n' "$task_commit"
    printf 'requested_seconds=%s\nseed=%s\noperation_limit=%s\n' "$task_seconds" "$task_seed" "$task_operations"
    printf 'started_utc=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    printf 'platform=%s\n' "$(uname -srm)"
    printf 'build_type=Release\nmode=%s\npace_us=%s\nnice_increment=10\n' "$task_mode" "$task_pace"
    if ((task_development)); then
        printf 'commit_pinned=false\nsource_mode=development_snapshot\n'
    else
        printf 'commit_pinned=true\nsource_mode=git_archive\n'
    fi
} > "$task_manifest"
trap 'task_exit=$?; printf "runner_exit_code=%s\nfinished_utc=%s\n" "$task_exit" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$task_manifest"' EXIT

if ((task_development)); then
    tar -C "$task_repo" -cf "$task_output/source.tar" LICENSE protocol core transports/shared_memory transports/linux_ipc qualification/processes
    git -C "$task_repo" diff -- LICENSE protocol core transports/shared_memory transports/linux_ipc qualification/processes > "$task_output/development.diff"
else
    git -C "$task_repo" archive --format=tar "$task_commit" LICENSE protocol core transports/shared_memory transports/linux_ipc qualification/processes > "$task_output/source.tar"
fi
mkdir -- "$task_output/source"
tar -C "$task_output/source" -xf "$task_output/source.tar"
printf 'source_sha256=%s\n' "$(sha256sum "$task_output/source.tar" | awk '{print $1}')" >> "$task_manifest"
cmake -S "$task_output/source/qualification/processes" -B "$task_output/build" \
    -DCMAKE_BUILD_TYPE=Release -DAETHER_SOURCE_ROOT="$task_output/source" \
    > "$task_output/configure.log" 2>&1
cmake --build "$task_output/build" -j2 > "$task_output/build.log" 2>&1
task_binary="$task_output/build/aether_process_campaign"
printf 'binary_sha256=%s\n' "$(sha256sum "$task_binary" | awk '{print $1}')" >> "$task_manifest"
ctest --test-dir "$task_output/build" --output-on-failure > "$task_output/preflight.log" 2>&1
printf 'Evidence directory: %s\n' "$task_output"
"$task_binary" --mode "$task_mode" --pace-us "$task_pace" --seconds "$task_seconds" --seed "$task_seed" --operations "$task_operations" \
    --report "$task_output/terminal.json" > "$task_output/campaign.log" 2>&1
cat "$task_output/terminal.json"

#!/usr/bin/env python3
"""Finite Linux IPC measurements against an extracted, exact-provenance SDK."""
import argparse
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import signal
import subprocess
import tarfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def run(arguments, *, log=None, timeout=120):
    process = subprocess.Popen([str(x) for x in arguments], cwd=ROOT, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True, start_new_session=True)
    try:
        output, _ = process.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        output, _ = process.communicate()
        if log:
            log.write_text(output)
        raise RuntimeError("Finite benchmark command timed out") from None
    if log:
        log.write_text(output)
    if process.returncode:
        raise RuntimeError(f"Command failed ({process.returncode}): {arguments}\n{output}")
    return output.strip()


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def text(path):
    try:
        return Path(path).read_text().strip()
    except OSError:
        return None


def machine():
    cpu = text('/proc/cpuinfo') or ''
    mem = text('/proc/meminfo') or ''
    governors = sorted({p.read_text().strip() for p in Path('/sys/devices/system/cpu').glob('cpu*/cpufreq/scaling_governor')})
    return {'system': platform.system(), 'release': platform.release(), 'machine': platform.machine(),
            'cpu_models': sorted(set(re.findall(r'^model name\s*:\s*(.*)$', cpu, re.M))),
            'logical_cpus': os.cpu_count(), 'page_size': os.sysconf('SC_PAGESIZE'), 'runner_affinity': sorted(os.sched_getaffinity(0)),
            'frequency_governors': governors, 'loadavg': text('/proc/loadavg'),
            'memory_kib': {key: int(value) for key, value in re.findall(r'^(MemTotal|MemAvailable|SwapTotal):\s*(\d+)', mem, re.M)}}


def quantiles(values):
    ordered = sorted(values)
    return {label: ordered[max(0, math.ceil(q * len(ordered)) - 1)]
            for label, q in (('p50', .50), ('p95', .95), ('p99', .99), ('max', 1.0))}


def inventory(mode):
    if mode == 'rpc':
        return {'application_request_bytes': 32, 'application_response_bytes': 32,
                'transport_request_bytes': 48, 'transport_response_bytes': 52,
                'eventfd_writes_per_exchange': 2,
                'shared_payload_copy_bytes_per_exchange': 200,
                'additional_rpc_payload_copy_bytes_per_exchange': 128,
                'basis': 'Source-derived logical byte copies, excluding metadata, zero initialization, validation and sample storage; not hardware traffic counters.'}
    return {'application_request_bytes': 64, 'application_response_bytes': 64,
            'transport_request_bytes': 64, 'transport_response_bytes': 64,
            'eventfd_writes_per_exchange': 0 if mode == 'seqpacket' else 2,
            'shared_payload_copy_bytes_per_exchange': 0 if mode == 'seqpacket' else 256,
            'socket_user_kernel_boundary_bytes_per_exchange': 256 if mode == 'seqpacket' else 0,
            'basis': 'Logical explicit payload copies/shared byte loops or user/kernel boundary volume; kernel-internal copies and hardware traffic are not measured.'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True, help='Installed Linux aggregate SDK archive with exact AETHER_SDK.json')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--samples', type=int, default=10000)
    parser.add_argument('--warmup', type=int, default=1000)
    parser.add_argument('--repetitions', type=int, default=3)
    parser.add_argument('--rpc-window', type=int, default=8)
    parser.add_argument('--parent-cpu', type=int, default=-1)
    parser.add_argument('--child-cpu', type=int, default=-1)
    parser.add_argument('--development', action='store_true', help='Allow an uncommitted harness; output is development evidence only')
    args = parser.parse_args()
    if platform.system() != 'Linux':
        parser.error('native Linux execution required')
    if not 1 <= args.samples <= 100000 or not 0 <= args.warmup <= 100000 or not 1 <= args.repetitions <= 5 or not 1 <= args.rpc_window <= 64:
        parser.error('samples/warmup <=100000, repetitions1..5, rpc-window1..64 required')
    if args.parent_cpu < -1 or args.child_cpu < -1:
        parser.error('CPU indices must be -1 (unpinned) or nonnegative')
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    if any(out.iterdir()):
        parser.error('output directory must be empty')
    sources = {p.name: sha(p) for p in HERE.iterdir() if p.is_file() and p.suffix in ('.cpp', '.py', '.md', '.txt')}
    revision = run(['git', 'rev-parse', 'HEAD'])
    committed = True
    for name in sources:
        found = subprocess.run(['git', 'show', f'{revision}:benchmarks/ipc/{name}'], cwd=ROOT, capture_output=True)
        committed &= found.returncode == 0 and hashlib.sha256(found.stdout).hexdigest() == sources[name]
    if not committed and not args.development:
        parser.error('benchmark sources must match committed HEAD; use --development only for functional checks')
    sdk = out / 'sdk'
    sdk.mkdir()
    with tarfile.open(args.sdk) as archive:
        archive.extractall(sdk, filter='data')
    manifest = json.loads((sdk / 'AETHER_SDK.json').read_text())
    if manifest.get('sdk') != 'linux-ipc' or manifest.get('platform') != 'linux' or manifest.get('architecture') != platform.machine() or not re.fullmatch('[0-9a-f]{40}', manifest.get('commit', '')):
        parser.error('requires matching native Linux aggregate SDK with an exact commit manifest')
    build = out / 'build'
    run(['cmake', '-S', HERE, '-B', build, '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', f'-DCMAKE_PREFIX_PATH={sdk}',
         '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF', '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF'], log=out/'configure.log')
    for line in (build/'CMakeCache.txt').read_text().splitlines():
        if re.match(r'aether_\w+_DIR:PATH=', line) and not Path(line.split('=', 1)[1]).resolve().is_relative_to(sdk):
            raise RuntimeError('Aether package resolved outside extracted SDK')
    run(['cmake', '--build', build, '--parallel', '2'], log=out/'build.log')
    executable = build/'ipc_benchmark'
    environment = {'before': machine(), 'sdk': manifest, 'sdk_archive_sha256': sha(args.sdk),
                   'benchmark_commit': revision, 'benchmark_sources_match_commit': committed,
                   'benchmark_source_sha256': sources, 'binary_sha256': sha(executable),
                   'development_only': args.development, 'arguments': vars(args) | {'sdk': str(args.sdk.resolve()), 'out': str(out)},
                   'compile_commands': json.loads((build/'compile_commands.json').read_text()),
                   'compiler_configuration': {p.name: p.read_text() for p in (build/'CMakeFiles').glob('*/CMakeCXXCompiler.cmake')}}
    rows = []
    modes = ['aether', 'direct', 'seqpacket', 'rpc']
    for repetition in range(args.repetitions):
        # Rotate order to expose, rather than always assigning, first-run effects.
        order = modes[repetition % len(modes):] + modes[:repetition % len(modes)]
        for mode in order:
            prefix = out/f'{repetition + 1}-{mode}'
            run([executable, mode, args.warmup, args.samples,
                 args.rpc_window if mode == 'rpc' else 1, args.parent_cpu, args.child_cpu, prefix],
                log=prefix.with_suffix('.log'), timeout=65)
            result = json.loads(prefix.with_suffix('.json').read_text())
            with prefix.with_suffix('.csv').open() as stream:
                samples = [{key: int(value) for key, value in row.items()} for row in csv.DictReader(stream)]
            if len(samples) != args.samples or result['tracer_pid'] != 0:
                raise RuntimeError('Missing samples or traced timing')
            sizes = inventory(mode)
            expected_request = args.samples * sizes['transport_request_bytes']
            expected_response = args.samples * sizes['transport_response_bytes']
            if (result['parent_operations']['published_transport_bytes'] != expected_request or
                    result['child_operations']['received_transport_bytes'] != expected_request or
                    result['child_operations']['published_transport_bytes'] != expected_response or
                    result['parent_operations']['received_transport_bytes'] != expected_response):
                raise RuntimeError('Measured transport byte inventory differs from validated exchanges')
            result.update({'repetition': repetition + 1,
                           'one_way_receive_ns': quantiles([s['one_way_ns'] for s in samples]),
                           'reply_one_way_receive_ns': quantiles([s['reply_one_way_ns'] for s in samples]),
                           'rtt_or_rpc_completion_ns': quantiles([s['rtt_or_completion_ns'] for s in samples]),
                           'exchanges_per_second': args.samples * 1e9 / result['elapsed_ns'],
                           'messages_per_second': 2 * args.samples * 1e9 / result['elapsed_ns'],
                           'bidirectional_application_bytes_per_second': 2 * result['application_payload_bytes'] * args.samples * 1e9 / result['elapsed_ns'],
                           'parent_observed_cpus': sorted({s['parent_cpu'] for s in samples}),
                           'child_observed_cpus': sorted({s['child_cpu'] for s in samples}),
                           'copy_inventory': inventory(mode), 'raw_samples': prefix.with_suffix('.csv').name})
            rows.append(result)
            print(f"{mode} repetition {repetition + 1}: {args.samples} validated exchanges", flush=True)
    environment['after'] = machine()
    if sources != {name: sha(HERE/name) for name in sources}:
        raise RuntimeError('Benchmark source changed during the measurement')
    (out/'environment.json').write_text(json.dumps(environment, indent=2, sort_keys=True) + '\n')
    (out/'results.json').write_text(json.dumps(rows, indent=2, sort_keys=True) + '\n')
    files = sorted(p for p in out.iterdir() if p.is_file())
    (out/'SHA256SUMS').write_text(''.join(f'{sha(p)}  {p.name}\n' for p in files))
    print(f'Raw samples and independent per-run results saved in {out}; no superiority claim inferred.')


if __name__ == '__main__':
    main()

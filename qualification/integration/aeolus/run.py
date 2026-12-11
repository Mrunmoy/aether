#!/usr/bin/env python3
"""Finite exact-source integration using two independently extracted SDK archives."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import signal
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[3]
RELATIVE = Path('qualification/integration/aeolus')
AEOLUS_HASH = '9d0d7f4b019219b1241610ef3af65c201d24d653012f407fe99f8334d75e9812'
AEOLUS_STAMP = 'c15354acaf6fb9f0c4a7e03b4a1d0967bbbfd24d'
AETHER_HASH = '96f8ac43fc0c2ac289bd3a9418767c530113ec1aa81a96eb9c22cbcd9f25ebf6'
AETHER_COMMIT = '0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--revision', required=True)
    parser.add_argument('--aether-sdk', type=Path, required=True)
    parser.add_argument('--aeolus-sdk', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if not re.fullmatch('[0-9a-f]{40}', args.revision):
        parser.error('full committed fixture revision required')
    if digest(args.aether_sdk) != AETHER_HASH or digest(args.aeolus_sdk) != AEOLUS_HASH:
        parser.error('SDK bytes differ from the reviewed package inputs')
    os.umask(0o077)
    out = args.output.resolve()
    out.mkdir(mode=0o700)
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE='1')
    commands = []

    def run(arguments, name, cwd=ROOT, timeout=90):
        command = [str(x) for x in arguments]
        process = subprocess.Popen(command, cwd=cwd, env=env, text=True,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   start_new_session=True)
        try:
            text, _ = process.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            text, _ = process.communicate()
            (out / (name + '.log')).write_text(text)
            raise RuntimeError('finite integration timeout: ' + name) from None
        (out / (name + '.log')).write_text(text)
        commands.append({'command': command, 'log': name + '.log', 'exit_code': process.returncode})
        (out / 'commands.json').write_text(json.dumps(commands, indent=2) + '\n')
        if process.returncode:
            raise RuntimeError('failed integration command: ' + name)
        return text

    archive = out / 'fixture-source.tar.gz'
    run(['git', 'archive', '--format=tar.gz', '--output=' + str(archive), args.revision, RELATIVE], 'archive')
    source = out / 'source'
    source.mkdir()
    with tarfile.open(archive) as tar:
        tar.extractall(source, filter='data')
    prefixes = []
    for label, path in [('aether', args.aether_sdk), ('aeolus', args.aeolus_sdk)]:
        prefix = out / label
        prefix.mkdir()
        with tarfile.open(path) as tar:
            tar.extractall(prefix, filter='data')
        if label == 'aeolus':
            prefix /= 'aeolus-0.1.0-linux-x86_64'
            assert (prefix / 'BUILD_COMMIT').read_text().strip() == AEOLUS_STAMP
        else:
            manifest = json.loads((prefix / 'AETHER_SDK.json').read_text())
            assert manifest['commit'] == AETHER_COMMIT and manifest['sdk'] == 'linux-ipc'
        prefixes.append(prefix)
    build = out / 'build'
    run(['cmake', '-S', source / RELATIVE, '-B', build, '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF',
         '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF',
         '-DCMAKE_PREFIX_PATH=' + ';'.join(str(p) for p in prefixes)], 'configure')
    resolved = {}
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if re.match(r'(aether_\w+|aeolus)_DIR:PATH=', line):
            name, path = line.split('=', 1)
            actual = Path(path).resolve()
            assert any(actual.is_relative_to(prefix) for prefix in prefixes), line
            resolved[name] = path
    assert 'aeolus_DIR:PATH' in resolved and 'aether_linux_ipc_DIR:PATH' in resolved
    run(['cmake', '--build', build, '--parallel', '2', '--verbose'], 'build')
    binary = build / 'integration'
    rows = []
    for repeat in range(3):
        modes = ['standalone', 'aeolus'] if repeat % 2 == 0 else ['aeolus', 'standalone']
        for mode in modes:
            text = run([binary, mode], f'{repeat + 1}-{mode}', timeout=20)
            assert 'PASS: bounded two-process RPC' in text
            records = [json.loads(line) for line in text.splitlines() if line.startswith('{')]
            assert len(records) == 2 and {r['role'] for r in records} == {'client', 'server'}
            assert records[0]['pid'] != records[1]['pid']
            for record in records:
                assert record['threads'] == 1 and record['aeolus_work_accepted'] == 0
                assert record['request_transport_bytes'] == 128 * 48
                assert record['response_transport_bytes'] == 120 * 52
                if record['role'] == 'client':
                    assert (record['submitted'], record['collected'], record['responded'],
                            record['cancelled'], record['timed_out'], record['late']) == (128, 128, 112, 8, 8, 8)
                    assert record['send_full'] > 0
                    assert record['idle_duration_ns'] == 25000000
                    assert record['idle_elapsed_ns'] >= record['idle_duration_ns']
                    assert record['idle_timer_callbacks'] == 1
                else:
                    assert record['server_sent'] == 120 and record['server_omitted'] == 8
                assert record['max_wakes_per_progress'] <= 1
                if mode == 'aeolus':
                    assert 0 < record['max_dispatch'] <= 4
                    assert record['aeolus_timers'] > 0 and record['aeolus_notifications'] > 0
                    if record['role'] == 'client':
                        assert record['modified_watches'] > 0
                record['logical_shared_frame_copy_bytes'] = (record['request_transport_bytes'] +
                                                              record['response_transport_bytes'])
                record['logical_rpc_payload_copy_bytes'] = (
                    (record['server_sent'] + record['response_full']) * 32
                    if record['role'] == 'server' else
                    (record['submitted'] + record['send_full']) * 32 + record['responded'] * 64)
                record['repetition'] = repeat + 1
                rows.append(record)
    manifest = {'fixture_revision': args.revision,
                'source_archive_sha256': digest(archive), 'binary_sha256': digest(binary),
                'aether_sdk_commit': AETHER_COMMIT, 'aether_sdk_sha256': AETHER_HASH,
                'aeolus_package_build_commit_stamp': AEOLUS_STAMP, 'aeolus_package_sha256': AEOLUS_HASH,
                'source_stamp_is_not_binary_reproducibility_proof': True,
                'platform': platform.platform(), 'architecture': platform.machine(),
                'cpu_models': sorted(set(re.findall(r'^model name\s*:\s*(.*)$', Path('/proc/cpuinfo').read_text(), re.M))),
                'affinity': sorted(os.sched_getaffinity(0)), 'load_average': os.getloadavg(),
                'resolved_packages': resolved, 'compiler_commands': json.loads((build / 'compile_commands.json').read_text()),
                'inventory': {'processes': 2, 'application_threads_per_process': 1,
                              'aether_spsc_lanes_per_connection': 2, 'lane_capacity': 4,
                              'pending_rpc_capacity': 8, 'payload_bytes': 32,
                              'aeolus_source_capacity_per_process': 8,
                              'aeolus_fd_watch_capacity_per_process': 3,
                              'aeolus_timer_capacity_per_process': 2,
                              'timer_policy': 'one-shot nearest actual deadline, rearm only on change',
                              'idle_probe_ns': 25000000,
                              'max_native_notifications_per_progress': 1,
                              'aeolus_deferred_work_capacity': 0,
                              'extra_payload_staging_queues': 0,
                              'server_retained_response_slots': 1,
                              'max_messages_drained_per_callback': 2,
                              'max_submissions_per_callback': 8,
                              'normal_submissions_per_callback': 2,
                              'max_dispatch_operations_per_run_once': 4,
                              'shared_payload_copy_bytes_total': 2 * (128 * 48 + 120 * 52),
                              'rpc_payload_copy_bytes_accepted_path': 128 * 32 + 120 * 32 + 112 * 32 * 2,
                              'copy_basis': 'Source-derived logical payload copies, not measured memory bus traffic. Per-process result rows include frame re-encoding on full-lane rejection. Excludes metadata, initialization, validation and OS control messages.'},
                'limits': ['No injected EINTR timeout retry or wake-write failure qualification',
                           'No Ouroboros integration or final all-three acceptance',
                           'Finite host qualification, no new eight-hour campaign',
                           'Baseline shares this executable and clock helper but initializes no Aeolus dispatcher/reactor',
                           'Context-switch and elapsed counters are observations, not superiority benchmarks']}
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2, sort_keys=True) + '\n')
    (out / 'results.json').write_text(json.dumps(rows, indent=2, sort_keys=True) + '\n')
    (out / 'SHA256SUMS').write_text(''.join(f'{digest(p)}  {p.name}\n' for p in sorted(out.iterdir()) if p.is_file() and p.name != 'SHA256SUMS'))
    print(json.dumps({'passed': True, 'runs': 6, 'process_records': len(rows), 'output': str(out)}))


if __name__ == '__main__':
    main()

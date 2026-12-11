#!/usr/bin/env python3
"""Bounded, nice-19 supplemental measurements; committed harness, installed runtime."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import signal
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[2]
RUNTIME = '0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551'
KERNEL = '4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae'

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def run(arguments, log, timeout=120):
    with log.open('w') as output:
        process = subprocess.Popen([str(x) for x in arguments], stdout=output,
                                   stderr=subprocess.STDOUT, start_new_session=True)
        try:
            result = process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            raise RuntimeError(f'Timed out: {arguments}; see {log}') from None
    if result:
        raise RuntimeError(f'Failed ({result}): {arguments}; see {log}')

def archive(repo, revision, destination, *paths):
    subprocess.run(['git', '-C', str(repo), 'archive', '--format=tar',
                    f'--output={destination}', revision, *paths], check=True, timeout=30)

def extract(source, destination):
    destination.mkdir()
    with tarfile.open(source) as archive_file:
        archive_file.extractall(destination, filter='data')

def environment():
    def read(path):
        try:
            return Path(path).read_text().strip()
        except OSError:
            return None
    return {'system': platform.uname()._asdict(), 'nice': os.getpriority(os.PRIO_PROCESS, 0),
            'affinity': sorted(os.sched_getaffinity(0)), 'cpuinfo': read('/proc/cpuinfo'),
            'loadavg': read('/proc/loadavg'), 'meminfo': read('/proc/meminfo'),
            'governors': {str(p): read(p) for p in Path('/sys/devices/system/cpu').glob('cpu*/cpufreq/scaling_governor')}}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--revision', required=True, help='Full committed harness SHA')
    parser.add_argument('--threadx-repo', type=Path, default=Path('/home/mrumoy/sandbox/embedded/rtos/threadx'))
    parser.add_argument('--concurrency-disclosure', required=True, help='Actual concurrent workloads; no quiet-host assumption')
    args = parser.parse_args()
    if platform.system() != 'Linux' or len(args.revision) != 40:
        parser.error('Linux and a full committed harness revision are required')
    if args.out.exists():
        parser.error('Output directory must not exist')
    os.setpriority(os.PRIO_PROCESS, 0, 19)
    out = args.out.resolve(); out.mkdir(parents=True)
    sdk_archive = args.sdk.resolve()
    archive(ROOT, args.revision, out/'harness.tar', 'benchmarks/supplemental', 'benchmarks/rtos', 'LICENSE')
    archive(args.threadx_repo, KERNEL, out/'threadx.tar', 'CMakeLists.txt', 'common',
            'ports/linux/gnu', 'utility/rtos_compatibility_layers/FreeRTOS', 'LICENSE.txt')
    extract(out/'harness.tar', out/'harness')
    extract(out/'threadx.tar', out/'threadx')
    extract(sdk_archive, out/'sdk')
    manifests = list((out/'sdk').rglob('AETHER_SDK.json'))
    if len(manifests) != 1:
        raise RuntimeError('Expected exactly one installed SDK manifest')
    sdk_manifest = json.loads(manifests[0].read_text())
    if sdk_manifest.get('commit') != RUNTIME or sdk_manifest.get('sdk') != 'linux-ipc' or sdk_manifest.get('platform') != 'linux' or sdk_manifest.get('architecture') != platform.machine():
        raise RuntimeError(f'Expected installed Linux IPC runtime {RUNTIME}; got {sdk_manifest}')
    source = out/'harness/benchmarks/supplemental'
    if (source/'run.py').read_bytes() != Path(__file__).read_bytes():
        raise RuntimeError('Invoke the exact committed runner selected by --revision')
    provenance = {'harness_revision': args.revision, 'runtime_revision': RUNTIME,
                  'sdk_path': str(sdk_archive), 'sdk_sha256': sha(sdk_archive),
                  'sdk_manifest': sdk_manifest,
                  'installed_runtime_archives': {str(p.relative_to(out/'sdk')): sha(p) for p in (out/'sdk').rglob('*.a')},
                  'threadx_revision': KERNEL,
                  'threadx_archive_sha256': sha(out/'threadx.tar'),
                  'harness_archive_sha256': sha(out/'harness.tar'),
                  'concurrency_disclosure': args.concurrency_disclosure,
                  'before': environment(), 'commands': [], 'runs': []}
    def command(values, log, timeout=120):
        provenance['commands'].append([str(x) for x in values])
        (out/'provenance.json').write_text(json.dumps(provenance, indent=2)+'\n')
        run(values, out/log, timeout)
    command(['cmake', '-S', source, '-B', out/'build', '-DCMAKE_BUILD_TYPE=Release',
             f'-DCMAKE_PREFIX_PATH={manifests[0].parent}', f'-DTHREADX_DIR={out / "threadx"}'], 'configure.log')
    command(['cmake', '--build', out/'build', '--parallel', '1'], 'build.log', 240)
    command(['c++', '--version'], 'compiler-version.log')
    command(['cmake', '--version'], 'cmake-version.log')
    binaries = [out/'build/fanout_benchmark', out/'build/threadx-benchmark/aether_threadx_benchmark']
    provenance['binaries'] = {str(p.relative_to(out)): sha(p) for p in binaries}
    for binary in binaries:
        command(['size', binary], binary.name+'-size.log')
        command(['readelf', '-d', binary], binary.name+'-dynamic.log')
    configurations = [('aether', 1), ('native', 1), ('aether', 4), ('native', 4)]
    for repetition in range(3):
        name = f'threadx-{repetition}'; destination = out/name; destination.mkdir()
        command([binaries[1], '256', str(20261210+repetition), destination, '32'], name+'/run.log', 45)
        command(['python3', source.parent/'rtos/verify.py', destination], name+'/verify.log')
        provenance['runs'].append({'kind': 'threadx', 'directory': name, 'repetition': repetition})
        order = configurations[repetition:] + configurations[:repetition]
        for mode, count in order:
            name = f'fanout-{repetition}-{mode}-{count}'; destination = out/name; destination.mkdir()
            command([binaries[0], mode, str(count), destination], name+'/run.log', 35)
            provenance['runs'].append({'kind': 'fanout', 'directory': name, 'repetition': repetition})
    provenance['after'] = environment()
    (out/'provenance.json').write_text(json.dumps(provenance, indent=2)+'\n')
    command(['python3', source/'verify.py', out], 'verify.log')
    provenance['result_files_sha256'] = {str(p.relative_to(out)): sha(p) for p in out.glob('*/*')
                                       if p.is_file() and p.suffix in ('.csv', '.json', '.log')}
    (out/'provenance.json').write_text(json.dumps(provenance, indent=2)+'\n')
    print(f'PASS: exact harness {args.revision}; retained data {out}')

if __name__ == '__main__':
    main()

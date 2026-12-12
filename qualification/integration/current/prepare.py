#!/usr/bin/env python3
"""Finite installed integration using exact corrected published dependencies."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import tarfile
import time

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', type=Path, required=True)
p.add_argument('--assets', type=Path, required=True)
p.add_argument('--output', type=Path, required=True)
p.add_argument('--aeolus-binary', action='store_true', help='Use published x86-64 Linux SDK instead of exact-source ABI rebuild')
a = p.parse_args()
a.source = a.source.resolve(); a.assets = a.assets.resolve(); a.output = a.output.resolve()
a.output.mkdir(parents=True, exist_ok=False)
cmake = os.environ.get('CMAKE', 'cmake')
records = []
packages = {
 'aeolus-0.1.2-src.tar.gz': 'dadd9e9a909469bb3ab3fd2b80e4d512ea48b5049986d9c39e1991383cead78a',
 'aeolus-0.1.2-linux-x86_64.tar.gz': '7636996c0d64bbe36427e99a955f68e63e772c4338435ea868843cc033ac6c60',
 'ouroboros-v2.0.1.tar.gz': 'b68c270d9c83df927203d94c8987d0ea23d922df2f796b4e87ca335f27d6866a',
}
for name, expected in packages.items():
    archive = a.assets / name
    assert hashlib.sha256(archive.read_bytes()).hexdigest() == expected, name
    dest = a.output / name.removesuffix('.tar.gz'); dest.mkdir()
    with tarfile.open(archive) as stream:
        stream.extractall(dest, filter='data')

def run(argv):
    started = time.monotonic()
    result = subprocess.run(list(map(str, argv)), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=900)
    with (a.output / 'commands.log').open('a') as log:
        log.write('$ ' + ' '.join(map(str, argv)) + '\n' + result.stdout)
    records.append(dict(argv=list(map(str, argv)), returncode=result.returncode, elapsed_seconds=time.monotonic()-started))
    (a.output / 'commands.json').write_text(json.dumps(records, indent=2)+'\n')
    if result.returncode:
        raise RuntimeError('command failed; see ' + str(a.output / 'commands.log'))

def build(source, name, options=(), tests=False):
    directory = a.output / ('build-' + name)
    prefix = a.output / ('install-' + name)
    run([cmake, '-S', source, '-B', directory, '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_INSTALL_PREFIX='+str(prefix), '-DCMAKE_INSTALL_LIBDIR=lib', *options])
    run([cmake, '--build', directory, '--parallel', '2'])
    if tests:
        run(['ctest', '--test-dir', directory, '--output-on-failure', '--no-tests=error', '--timeout', '60'])
    run([cmake, '--install', directory])
    return prefix

aether = build(a.source, 'aether', ['-DAETHER_BUILD_LINUX_IPC=ON', '-DAETHER_BUILD_LITE_CORE=ON', '-DAETHER_BUILD_BYTE_STREAM=ON'], True)
if a.aeolus_binary:
    assert platform.machine() == 'x86_64' and platform.system() == 'Linux'
    aeolus = a.output / 'aeolus-0.1.2-linux-x86_64/aeolus-0.1.2-linux-x86_64'
else:
    aeolus = build(a.output / 'aeolus-0.1.2-src/aeolus-0.1.2', 'aeolus', ['-DAEOLUS_BUILD_TESTS=OFF', '-DAEOLUS_BUILD_EXAMPLES=OFF'])
ouroboros = a.output / 'ouroboros-v2.0.1'
directory = a.output / 'integration'
run([cmake, '-S', a.source / 'qualification/integration/current', '-B', directory, '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_PREFIX_PATH='+ ';'.join(map(str,[aether,aeolus,ouroboros])), '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF', '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF'])
run([cmake, '--build', directory, '--parallel', '2'])
run(['ctest', '--test-dir', directory, '--output-on-failure', '--no-tests=error', '--timeout', '60'])
for line in (directory/'CMakeCache.txt').read_text().splitlines():
    if line.startswith(('aeolus_DIR:PATH=', 'ouroboros_DIR:PATH=', 'aether_')) and '_DIR:PATH=' in line:
        assert Path(line.split('=',1)[1]).resolve().is_relative_to(a.output), line
manifest=dict(passed=True, architecture=platform.machine(), pointer_bits=__import__('struct').calcsize('P')*8, packages=packages, aeolus_binary=a.aeolus_binary, aeolus_revision='7adec432c7e9e96f43be9fea9098eeab90052733', ouroboros_revision='81c6dd10a06597a31e3edcbabf0115f271596c86', imported_targets=(directory/'imported-targets.txt').read_text(), combined=json.loads((directory/'combined-evidence/verification.json').read_text()), commands=len(records))
(a.output/'result.json').write_text(json.dumps(manifest,indent=2)+'\n')
print(json.dumps(dict(passed=True,architecture=manifest['architecture'],commands=len(records))))

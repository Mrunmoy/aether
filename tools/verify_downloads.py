#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Verify actual downloaded release assets and run isolated installed consumers.

Usage: python3 tools/verify_downloads.py DOWNLOAD_DIRECTORY EXACT_SHA OUTPUT_DIRECTORY
Optional fourth argument is the expected release version (default v0.1.1).
Requires Linux C/C++, Python/pytest, ARM GNU tools and qemu-system-arm.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile

assets = Path(sys.argv[1]).resolve()
revision = sys.argv[2]
out = Path(sys.argv[3]).resolve()
assert re.fullmatch('[0-9a-f]{40}', revision)
out.mkdir(parents=True, exist_ok=False)
records = []
env = dict(os.environ, PYTEST_DISABLE_PLUGIN_AUTOLOAD='1', PYTHONDONTWRITEBYTECODE='1')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(args, cwd=out, timeout=180):
    result = subprocess.run(list(map(str, args)), cwd=cwd, env=env, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
    with (out / 'commands.log').open('a') as log:
        log.write('$ ' + ' '.join(map(str, args)) + '\n' + result.stdout)
    assert result.returncode == 0, f'command failed: {args}; see commands.log'
    return result.stdout


def extract(archive, destination):
    destination.mkdir()
    with tarfile.open(archive) as tar:
        tar.extractall(destination, filter='data')


checksums = {}
for line in (assets / 'SHA256SUMS').read_text().splitlines():
    expected, name = line.split('  ', 1)
    assert Path(name).name == name and name not in checksums
    assert digest(assets / name) == expected, name
    checksums[name] = expected
assert {p.name for p in assets.iterdir()} == set(checksums) | {'SHA256SUMS'}
provenance = json.loads((assets / 'provenance.json').read_text())
expected_version = sys.argv[4] if len(sys.argv) > 4 else 'v0.1.1'
assert provenance['commit'] == revision and provenance['version'] == expected_version
source_archive = next(assets.glob('aether-source-*.tar.gz'))
assert digest(source_archive) == provenance['source_archive_sha256']
source = out / 'source'
extract(source_archive, source)
assert not list(source.rglob('*.bundle')) and not list(source.rglob('*.tar.gz'))
prefixes = {}
for sdk in provenance['sdks']:
    prefix = out / ('sdk-' + sdk['sdk'])
    extract(assets / sdk['archive'], prefix)
    manifest = json.loads((prefix / 'AETHER_SDK.json').read_text())
    assert manifest == sdk['manifest'] and manifest['commit'] == revision
    assert manifest['version'] == expected_version
    prefixes[sdk['sdk']] = prefix
assert set(prefixes) == {'core', 'lite', 'shared', 'linux', 'byte', 'hosted-dev', 'idl', 'python'}


def consume(name, fixture, components, executable=None, ctest=False, extra=(), parent_file=None):
    project = out / ('consumer-' + name)
    shutil.copytree(source / fixture, project)
    if parent_file:
        shutil.copyfile((source / fixture).parent / parent_file, project / parent_file)
        cmake = project / 'CMakeLists.txt'
        cmake.write_text(cmake.read_text().replace('../' + parent_file, parent_file))
    build = out / ('build-' + name)
    run(['cmake', '-S', project, '-B', build, '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_PREFIX_PATH=' + ';'.join(str(prefixes[c]) for c in components),
         '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF', '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF', *extra])
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if re.match(r'aether_\w+_DIR:PATH=', line):
            path = Path(line.split('=', 1)[1]).resolve()
            assert any(path.is_relative_to(prefixes[c]) for c in components), line
    run(['cmake', '--build', build, '--parallel', '2'])
    if ctest:
        run(['ctest', '--test-dir', build, '--output-on-failure', '--no-tests=error', '--timeout', '60'])
    if executable:
        run([build / executable])
    records.append({'consumer': name, 'result': 'passed'})


consume('core', 'core/examples/consume', ['core'], 'consumer')
consume('lite', 'aether-lite/portable/tests/consumer', ['lite'], 'aether_lite_consumer')
consume('shared', 'transports/shared_memory/tests/consumer', ['shared'], 'consumer')
consume('shared-sender', 'transports/shared_memory/tests/consumer', ['linux'], 'consumer', extra=['-DWITH_SENDER=ON'])
for name, sdk, file in [('linux_ipc', 'linux', 'linux_ipc_test.cpp'),
                        ('linux_service', 'linux', 'service_test.cpp'),
                        ('hosted_c', 'linux', 'process_test.c'),
                        ('byte_stream', 'byte', 'pump_test.cpp'),
                        ('hosted_ipc', 'hosted-dev', 'hosted_ipc_test.cpp')]:
    consume(name, f'transports/{name}/tests/consumer', [sdk], ctest=True, parent_file=file)
contracts = source / 'tools/package_consumers/contracts'
for name in ['events.idl', 'sensor.idl', 'cross_service.c', 'cross_service.h', 'cross_main.c', 'cross_cpp.cpp']:
    shutil.copyfile(source / 'tools/ipcgen/test/fixtures/core' / name, contracts / name)
consume('generated-contracts', 'tools/package_consumers/contracts', ['idl', 'core', 'lite'], ctest=True)
env.update(AETHER_STREAM_PACKAGE_PREFIX=str(prefixes['python']),
           AETHER_STREAM_IPCGEN=str(prefixes['idl'] / 'bin/aether-ipcgen.py'),
           AETHER_STREAM_SDK_PREFIX=str(prefixes['lite']))
run([sys.executable, '-m', 'pytest', str(source / 'tools/aether_stream/tests'), '-q'])
records.append({'consumer': 'python-stream', 'result': 'passed'})
arm = json.loads((assets / 'arm-qualification.json').read_text())
assert arm['source_revision'] == revision
if expected_version != 'v0.1.0':
    assert arm['version'] == expected_version
for profile, data in arm['targets'].items():
    archive = assets / data['archive']
    assert digest(archive) == data['archive_sha256']
    prefix = out / ('arm-' + profile)
    extract(archive, prefix)
    manifest = json.loads((prefix / 'share/aether-arm/manifest.json').read_text())
    assert manifest['source_revision'] == revision
    if expected_version != 'v0.1.0':
        assert manifest['version'] == expected_version
    for config in prefix.rglob('*ConfigVersion.cmake'):
        assert f'set(PACKAGE_VERSION "{expected_version[1:]}")' in config.read_text(), str(config)
    for line in (prefix / 'SHA256SUMS').read_text().splitlines():
        expected, name = line.split('  ', 1)
        path = (prefix / name).resolve()
        assert path.is_relative_to(prefix) and digest(path) == expected
    for language in ['c', 'cpp']:
        build = out / f'arm-{profile}-{language}'
        run(['cmake', '-S', source / 'tools/package_consumers/arm', '-B', build,
             '-DCMAKE_BUILD_TYPE=MinSizeRel', f'-DCMAKE_PREFIX_PATH={prefix}',
             f'-DCMAKE_TOOLCHAIN_FILE={prefix}/share/aether-arm/toolchain.cmake',
             '-DAETHER_CONSUMER_C_ONLY=' + ('ON' if language == 'c' else 'OFF'),
             '-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF', '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF'])
        run(['cmake', '--build', build, '--parallel', '2'])
        for line in (build / 'CMakeCache.txt').read_text().splitlines():
            if re.match(r'aether_\w+_DIR:PATH=', line):
                assert Path(line.split('=', 1)[1]).resolve().is_relative_to(prefix)
        image = build / 'sdk_consumer'
        assert not run(['arm-none-eabi-nm', '-u', image]).strip()
        result = 'cross-linked'
        if profile == 'm0':
            output = run(['qemu-system-arm', '-M', 'microbit', '-nographic',
                          '-semihosting-config', 'enable=on,target=native', '-kernel', image], timeout=20)
            assert 'AETHER INSTALLED ARM ' + ('C99' if language == 'c' else 'CPP') + ' SDK PASS' in output
            result = 'QEMU executed'
        records.append({'consumer': f'arm-{profile}-{language}', 'result': result})
(out / 'verification.json').write_text(json.dumps({
    'commit': revision, 'download_checksums': checksums,
    'consumers': records, 'physical_hardware_qualified': False}, indent=2) + '\n')
print(f'Verified {len(checksums)} downloaded assets and {len(records)} consumer groups; report: {out}')

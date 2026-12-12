#!/usr/bin/env python3
"""Build-only: published Aether source with the unchanged qualified UART fixture."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile

EXPECTED = 'b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2'
PUBLISHED_REVISION = '9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16'
FIXTURE_REVISION = '5d088f0'


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--aether', type=Path, required=True)
    parser.add_argument('--repository', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--toolchain', type=Path, default=Path('/nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1'))
    parser.add_argument('--cmake', default='/nix/store/7va01f1pa6bkxy2a869dx148ajxx16dd-cmake-3.31.6/bin/cmake')
    args = parser.parse_args()
    if digest(args.aether) != EXPECTED:
        parser.error('published Aether archive checksum mismatch')
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    archive = out / args.aether.name
    shutil.copy2(args.aether, archive)
    revision = subprocess.check_output(['git', '-C', str(args.repository), 'rev-parse', FIXTURE_REVISION+'^{commit}'], text=True).strip()
    fixture = out / 'fixture.tar'
    subprocess.run(['git', '-C', str(args.repository), 'archive', '--output='+str(fixture), revision, 'qualification/physical/h743'], check=True)
    source = out / 'source'
    source.mkdir()
    for path in (archive, fixture):
        with tarfile.open(path) as tar:
            tar.extractall(source, filter='data')
    env = dict(os.environ, PATH=str(args.toolchain/'bin')+':'+os.environ['PATH'])
    build = out / 'firmware'
    platform = source / 'qualification/physical/h743/platforms'
    manifest = dict(platform='uart', development=False, revision=revision,
                    fixture_revision=revision, published_revision=PUBLISHED_REVISION,
                    published_version='0.1.0', published_archive_sha256=digest(archive),
                    fixture_archive_sha256=digest(fixture), kernel_dependencies={},
                    cache_requested=False, hardware_access=False, commands=[],
                    scope='Aether-only published-source UART image; separate from combined B workload')
    def run(argv, name):
        argv = [str(value) for value in argv]
        manifest['commands'].append(argv)
        (out/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
        with (out/name).open('wb') as log:
            subprocess.run(argv, env=env, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=360)
    run([args.cmake, '-S', platform, '-B', build, '-DCMAKE_TOOLCHAIN_FILE='+str(platform/'common/toolchain.cmake'), '-DCMAKE_BUILD_TYPE=MinSizeRel', '-DAETHER_H743_PLATFORM=uart'], 'configure.log')
    run([args.cmake, '--build', build, '--parallel', '2'], 'build.log')
    run([args.toolchain/'bin/arm-none-eabi-gcc', '--version'], 'compiler.log')
    run([args.cmake, '--version'], 'cmake.log')
    binary = build/'aether_h743'
    run([args.toolchain/'bin/arm-none-eabi-size', binary], 'size.log')
    run([args.toolchain/'bin/arm-none-eabi-nm', '-S', binary], 'symbols.log')
    manifest['binary'] = dict(path=str(binary), sha256=digest(binary))
    manifest['artifacts'] = {str(path.relative_to(out)): digest(path) for path in
                             [build/'aether_h743.hex', build/'aether_h743.map',
                              *sorted((build/'transport/generated').glob('echo_core.*')),
                              source/'qualification/physical/h743/transport/driver.py']}
    manifest['result'] = 'BUILD_PASS_NOT_PHYSICAL_EXECUTION'
    (out/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
    print(json.dumps(manifest['binary']))


if __name__ == '__main__':
    main()

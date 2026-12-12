#!/usr/bin/env python3
"""Build frozen H743-A native USB/DMA fixture from published inputs; no hardware access."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tarfile


def sha(path):
    with Path(path).open('rb') as stream:
        digest = hashlib.sha256()
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
        return digest.hexdigest()


def package(archive, checksums, destination):
    expected = [line.split()[0] for line in checksums.read_text().splitlines()
                if len(line.split()) >= 2 and Path(line.split()[-1].lstrip('*')).name == archive.name]
    if len(expected) != 1 or sha(archive) != expected[0]:
        raise ValueError('published package checksum mismatch: ' + str(archive))
    destination.mkdir()
    with tarfile.open(archive) as stream:
        stream.extractall(destination, filter='data')
    return {'archive': str(archive), 'sha256': expected[0], 'checksum_file': str(checksums)}


def verify_tree(archive, directory):
    count = 0
    with tarfile.open(archive) as stream:
        for member in stream:
            path = directory / member.name
            if member.isfile():
                digest = hashlib.sha256()
                source = stream.extractfile(member)
                while chunk := source.read(1024 * 1024):
                    digest.update(chunk)
                if digest.hexdigest() != sha(path):
                    raise ValueError('kernel input differs from retained archive: ' + str(path))
                count += 1
            elif member.issym() and os.readlink(path) != member.linkname:
                raise ValueError('kernel symlink differs: ' + str(path))
    return count


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--revision', required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--aether-package', type=Path, required=True)
    p.add_argument('--aether-checksums', type=Path, required=True)
    p.add_argument('--ouroboros-package', type=Path, required=True)
    p.add_argument('--ouroboros-checksums', type=Path, required=True)
    p.add_argument('--kernel-dir', type=Path, required=True)
    p.add_argument('--kernel-manifest', type=Path, required=True)
    p.add_argument('--toolchain', type=Path, default=Path('/nix/store/8im8fi1g72flhxjqarv43ykdcdjcl5sw-gcc-arm-embedded-15.3.rel1'))
    p.add_argument('--cmake', default='/nix/store/7va01f1pa6bkxy2a869dx148ajxx16dd-cmake-3.31.6/bin/cmake')
    p.add_argument('--python', default='/home/mrumoy/sandbox/embedded/stm32f407-zephyr/.venv/bin/python3')
    p.add_argument('--dtc', default='/nix/store/gmrsn4zmv9slvywpqwi2f5pikw29612a-dtc-1.7.2/bin/dtc')
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=False)
    repo = Path(subprocess.check_output(['git', '-C', str(Path(__file__).parent), 'rev-parse', '--show-toplevel'], text=True).strip())
    revision = subprocess.check_output(['git', '-C', str(repo), 'rev-parse', a.revision + '^{commit}'], text=True).strip()
    relative = Path(__file__).parent.relative_to(repo)
    archive = a.out / 'fixture.tar'
    subprocess.run(['git', '-C', str(repo), 'archive', '--output=' + str(archive), revision, str(relative)], check=True)
    snapshot = a.out / 'fixture'
    snapshot.mkdir()
    with tarfile.open(archive) as stream:
        stream.extractall(snapshot, filter='data')
    manifest = {'fixture_revision': revision, 'fixture_archive_sha256': sha(archive), 'commands': [], 'hardware_access': False,
                'aether_version': '0.1.0', 'ouroboros_version': '2.0.0',
                'aether_build_kind': 'exact published source rebuilt for GCC15.3 softfp Zephyr ABI; not a precompiled archive'}
    manifest['aether'] = package(a.aether_package, a.aether_checksums, a.out / 'aether')
    manifest['ouroboros'] = package(a.ouroboros_package, a.ouroboros_checksums, a.out / 'ouroboros')
    if manifest['aether']['sha256'] != 'b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2' or manifest['ouroboros']['sha256'] != 'df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073':
        raise ValueError('inputs are not the qualified published Aether0.1.0/Ouroboros2.0.0 packages')
    original = json.loads(a.kernel_manifest.read_text())['dependencies']
    manifest['kernels'] = {}
    for name in ('zephyr', 'cmsis', 'cmsis_6', 'hal_stm32'):
        tar = a.kernel_dir / (name + '.tar')
        if sha(tar) != original[name]['archive_sha256']:
            raise ValueError('kernel archive mismatch: ' + name)
        count = verify_tree(tar, a.kernel_dir / name)
        manifest['kernels'][name] = original[name] | {'verified_files': count}
    env = os.environ | {'ZEPHYR_BASE': str(a.kernel_dir / 'zephyr'), 'ZEPHYR_TOOLCHAIN_VARIANT': 'gnuarmemb',
                        'GNUARMEMB_TOOLCHAIN_PATH': str(a.toolchain)}
    def run(command, log, timeout=360):
        command = list(map(str, command))
        manifest['commands'].append(command)
        (a.out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
        with (a.out / log).open('w') as output:
            subprocess.run(command, env=env, stdout=output, stderr=subprocess.STDOUT, check=True, timeout=timeout)
    try:
        run([a.cmake, '-S', snapshot / relative / 'firmware', '-B', a.out / 'build', '-DBOARD=aether_h743',
             '-DBUILD_VERSION=' + original['zephyr']['revision'], '-DPython3_EXECUTABLE=' + a.python, '-DDTC=' + a.dtc,
             '-DAETHER_ROOT=' + str(a.out / 'aether'), '-DOUROBOROS_PREFIX=' + str(a.out / 'ouroboros'),
             '-DZEPHYR_MODULES=' + ';'.join(str(a.kernel_dir / n) for n in ('cmsis', 'cmsis_6', 'hal_stm32'))], 'configure.log')
        run([a.cmake, '--build', a.out / 'build', '-j2'], 'build.log')
        binary = a.out / 'build/zephyr/zephyr.elf'
        run([a.toolchain / 'bin/arm-none-eabi-gcc', '--version'], 'compiler.log')
        run([a.toolchain / 'bin/arm-none-eabi-size', binary], 'size.log')
        run([a.toolchain / 'bin/arm-none-eabi-nm', '-S', binary], 'symbols.log')
        manifest.update(result='BUILD_PASS_NOT_PHYSICAL_EXECUTION', firmware=str(binary), firmware_sha256=sha(binary),
                        map_sha256=sha(a.out / 'build/zephyr/zephyr.map'), config_sha256=sha(a.out / 'build/zephyr/.config'))
    except BaseException as error:
        manifest.update(result='BUILD_FAILED', error=repr(error))
        raise
    finally:
        (a.out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')

if __name__ == '__main__':
    main()

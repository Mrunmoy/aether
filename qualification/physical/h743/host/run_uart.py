#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Flash and test binary UART only on the allocated H743 and probe."""
import argparse
import fcntl
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
from run_board import OPENOCD, PROBE, UART

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--firmware', required=True, type=Path)
parser.add_argument('--generated', required=True, type=Path)
parser.add_argument('--output', required=True, type=Path)
parser.add_argument('--samples', type=int, default=128)
parser.add_argument('--build-manifest', type=Path)
args = parser.parse_args()
firmware = args.firmware.resolve(strict=True)
if any(c in str(firmware) for c in '{}\r\n'):
    raise ValueError('unsupported firmware path')
args.output.mkdir(parents=True, exist_ok=False)
shutil.copy2(firmware, args.output / 'firmware.elf')
shutil.copy2(args.generated, args.output / 'echo_core.py')
build = None
if args.build_manifest:
    build = json.loads(args.build_manifest.read_text())
    if build['development'] or build['platform'] != 'uart' or build['binary']['sha256'] != hashlib.sha256(firmware.read_bytes()).hexdigest():
        raise ValueError('frozen UART build identity mismatch')
    shutil.copy2(args.build_manifest, args.output / 'build-manifest.json')
command = [OPENOCD, '-f', 'interface/cmsis-dap.cfg', '-c', 'adapter serial ' + PROBE,
           '-c', 'transport select swd', '-f', 'target/stm32h7x.cfg']
for item in ['adapter speed 100', 'gdb_port disabled; tcl_port disabled; telnet_port disabled',
             'reset_config srst_only srst_nogate connect_assert_srst', 'init', 'reset halt',
             'set uid [read_memory 0x1FF1E800 32 3]; if {[lindex $uid 0] != 0x00340017 || [lindex $uid 1] != 0x3033510a || [lindex $uid 2] != 0x31373838} {error "allocated silicon UID mismatch"}',
             'adapter speed 1000', 'program {' + str(firmware) + '} verify',
             'echo AETHER_FLASH_VERIFIED', 'reset run', 'shutdown']:
    command += ['-c', item]
manifest = {'probe_serial': PROBE, 'uart': UART, 'command': command,
            'firmware_sha256': hashlib.sha256(firmware.read_bytes()).hexdigest(),
            'build_revision': build['revision'] if build else 'development-unqualified'}
(args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
with open('/tmp/aether-' + PROBE + '.lock', 'a') as lock:
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=45)
    (args.output / 'flash.log').write_bytes(result.stdout)
    if result.returncode or b'AETHER_FLASH_VERIFIED' not in result.stdout:
        raise SystemExit('flash verification failed')
driver = Path(__file__).resolve().parents[1] / 'transport' / 'driver.py'
with (args.output / 'driver.log').open('wb') as log:
    result = subprocess.run([sys.executable, str(driver), '--device', UART,
        '--firmware', str(args.output.resolve() / 'firmware.elf'), '--generated', str(args.generated.resolve()),
        '--samples', str(args.samples), '--output', str(args.output.resolve() / 'uart-result.json')],
        stdout=log, stderr=subprocess.STDOUT, timeout=60)
print((args.output / 'driver.log').read_text())
raise SystemExit(result.returncode)

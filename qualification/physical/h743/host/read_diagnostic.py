#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Halt only the allocated H743 and preserve its diagnostic RAM mirror.

This is finite-run SWD evidence, never persistent UART acceptance.
"""
import argparse
import fcntl
import hashlib
import json
from pathlib import Path
import subprocess
from run_board import OPENOCD, PROBE

NM = '/nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1/bin/arm-none-eabi-nm'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    symbols = {}
    for line in subprocess.check_output([NM, '-S', str(args.firmware)], text=True).splitlines():
        parts = line.split()
        if len(parts) == 4:
            symbols[parts[3]] = (int(parts[0], 16), int(parts[1], 16))
    commands = ['adapter serial ' + PROBE, 'transport select swd']
    command = [OPENOCD, '-f', 'interface/cmsis-dap.cfg']
    for item in commands:
        command += ['-c', item]
    command += ['-f', 'target/stm32h7x.cfg']
    commands = ['adapter speed 100', 'gdb_port disabled; tcl_port disabled; telnet_port disabled',
                'init', 'halt', 'wait_halt 5000',
                'set uid [read_memory 0x1FF1E800 32 3]; if {[lindex $uid 0] != 0x00340017 || [lindex $uid 1] != 0x3033510a || [lindex $uid 2] != 0x31373838} {error "allocated silicon UID mismatch"}']
    names = ['h743_log_buffer', 'h743_log_total', 'h743_terminal_status']
    if 'h743_fault_snapshot' in symbols:
        names.append('h743_fault_snapshot')
    for name in names:
        address, size = symbols[name]
        destination = (args.output / (name + '.bin')).resolve()
        if any(c in str(destination) for c in '{}\r\n'):
            raise ValueError('unsupported output path')
        commands.append(f'dump_image {{{destination}}} 0x{address:x} {size}')
    commands += ['echo AETHER_DIAGNOSTIC_SAVED', 'shutdown']
    for item in commands:
        command += ['-c', item]
    with open('/tmp/aether-' + PROBE + '.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=45)
    (args.output / 'openocd.log').write_bytes(result.stdout)
    if result.returncode or b'AETHER_DIAGNOSTIC_SAVED' not in result.stdout:
        raise SystemExit('diagnostic read failed; inspect openocd.log')
    total = int.from_bytes((args.output / 'h743_log_total.bin').read_bytes(), 'little')
    terminal = int.from_bytes((args.output / 'h743_terminal_status.bin').read_bytes(), 'little')
    buffer = (args.output / 'h743_log_buffer.bin').read_bytes()
    data = bytes(buffer[index % len(buffer)] for index in range(max(total-len(buffer), 0), total))
    (args.output / 'diagnostic.txt').write_bytes(data)
    report = {'probe': PROBE, 'firmware_sha256': hashlib.sha256(args.firmware.read_bytes()).hexdigest(),
              'total_logged_bytes': total, 'retained_bytes': len(data), 'terminal_status': terminal,
              'complete_mirror': total <= len(buffer),
              'scope': 'halted SWD diagnostic mirror; not UART or continuous endurance acceptance'}
    (args.output / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report))
    print(data.decode(errors='replace'))


if __name__ == '__main__':
    main()

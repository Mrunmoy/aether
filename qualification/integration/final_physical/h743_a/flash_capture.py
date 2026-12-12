#!/usr/bin/env python3
"""UID-guarded H743-A programming and durable exclusive UART capture."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import serial
import shutil
import subprocess
import signal
import time

PROBE = '1029'
UART = '/dev/serial/by-id/usb-Raspberry_Pi_Debugprobe_Zero__CMSIS-DAP__1029-if01'
OPENOCD = '/nix/store/5ckgr2n99vblxvy8sprpgrb5wgbalzrn-openocd-0.12.0/bin/openocd'

def interrupted(signum, frame):
    raise KeyboardInterrupt('supervisor termination')


def main():
    signal.signal(signal.SIGTERM, interrupted)
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--firmware', type=Path, required=True)
    p.add_argument('--build-manifest', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--seconds', type=int, default=120)
    p.add_argument('--stop-on-terminal', action='store_true')
    a = p.parse_args()
    build = json.loads(a.build_manifest.read_text())
    digest = hashlib.sha256(a.firmware.read_bytes()).hexdigest()
    if build.get('result') != 'BUILD_PASS_NOT_PHYSICAL_EXECUTION' or build.get('firmware_sha256') != digest:
        raise ValueError('frozen firmware/build manifest mismatch')
    if any(c in str(a.firmware) for c in '{}\n\r'):
        raise ValueError('unsupported firmware path')
    a.out.mkdir(parents=True, exist_ok=False)
    shutil.copy2(a.firmware, a.out / 'firmware.elf')
    shutil.copy2(a.build_manifest, a.out / 'build-manifest.json')
    command = [OPENOCD, '-f', 'interface/cmsis-dap.cfg', '-c', 'adapter serial ' + PROBE,
               '-c', 'transport select swd', '-f', 'target/stm32h7x.cfg']
    guard = 'set uid [read_memory 0x1FF1E800 32 3]; if {[lindex $uid 0] != 0x00170035 || [lindex $uid 1] != 0x3033510e || [lindex $uid 2] != 0x31373838} {error "allocated silicon UID mismatch"}'
    for item in ['adapter speed 100', 'gdb_port disabled; tcl_port disabled; telnet_port disabled',
                 'reset_config srst_only srst_nogate connect_assert_srst', 'init', 'reset halt', guard,
                 'echo $uid', 'adapter speed 1000', 'program {' + str(a.firmware.resolve()) + '} verify',
                 'reset run', 'shutdown']:
        command += ['-c', item]
    (a.out / 'manifest.json').write_text(json.dumps(dict(command=command, firmware_sha256=digest,
        probe=PROBE, expected_uid='00170035-3033510E-31373838', uart=UART,
        fixture_revision=build['fixture_revision'], capture_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest()), indent=2) + '\n')
    with open('/tmp/aether-1029.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        with serial.Serial(UART, 115200, timeout=.1, exclusive=True) as port:
            port.dtr = True
            port.reset_input_buffer()
            with (a.out / 'flash.log').open('wb') as log:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)
            start = time.monotonic()
            checkpoint = start + 60
            pending = b''
            terminal = False
            boot_observed = False
            with (a.out / 'uart.bin').open('wb') as raw, (a.out / 'uart.jsonl').open('w') as log:
                while time.monotonic() - start < a.seconds:
                    data = port.read(4096)
                    if data:
                        raw.write(data); raw.flush(); pending += data
                        while b'\n' in pending:
                            line, pending = pending.split(b'\n', 1)
                            text = line.decode(errors='replace').rstrip('\r')
                            record = {'elapsed': time.monotonic() - start, 'text': text}
                            log.write(json.dumps(record) + '\n'); log.flush()
                            print(json.dumps(record), flush=True)
                            boot_observed |= text.endswith('AETHER_NATIVE_USB_BOOT cache=3')
                            terminal |= boot_observed and text == 'AETHER_NATIVE_USB_TERMINAL result=1'
                    else:
                        os.fsync(raw.fileno()); os.fsync(log.fileno())
                    if time.monotonic() >= checkpoint:
                        log.write(json.dumps({'host_checkpoint_s': time.monotonic() - start}) + '\n')
                        log.flush(); os.fsync(log.fileno())
                        checkpoint += 60
                    if terminal and a.stop_on_terminal:
                        break
                raw.flush(); log.flush(); os.fsync(raw.fileno()); os.fsync(log.fileno())
            (a.out / 'capture-result.json').write_text(json.dumps(dict(terminal_observed=terminal,
                capture_elapsed_s=time.monotonic() - start, raw_sha256=hashlib.sha256((a.out / 'uart.bin').read_bytes()).hexdigest()), indent=2) + '\n')
            if not terminal:
                raise RuntimeError('capture ended without successful firmware terminal')

if __name__ == '__main__':
    main()

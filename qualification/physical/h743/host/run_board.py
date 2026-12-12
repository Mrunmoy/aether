#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Serial-locked H743 flash and durable UART capture; no probe autodetection."""
import argparse
import datetime
import fcntl
import hashlib
import json
import os
from pathlib import Path
import subprocess
import time
import shutil
import tarfile
import serial

PROBE = 'E660C0D1C78B2E32'
UART = '/dev/serial/by-id/usb-Raspberry_Pi_Debugprobe_on_Pico__CMSIS-DAP__' + PROBE + '-if01'
OPENOCD = '/nix/store/5ckgr2n99vblxvy8sprpgrb5wgbalzrn-openocd-0.12.0/bin/openocd'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firmware', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--timeout', type=float, default=30)
    parser.add_argument('--expect', default='AETHER H743 TERMINAL PASS')
    parser.add_argument('--seconds', type=int, help='Require complete mixed workload terminal arithmetic and sample inventory')
    parser.add_argument('--cache-state', type=int, choices=range(4), help='Required observed CCR cache profile')
    parser.add_argument('--build-manifest', type=Path, help='Frozen build.py manifest; enforce revision, ELF, duration and cache identity')
    parser.add_argument('--minimum-wall-seconds', type=float, default=0, help='Require START-to-STOP duration with two seconds of receive-timestamp margin')
    args = parser.parse_args()
    firmware = args.firmware.resolve(strict=True)
    build_manifest = None
    if args.build_manifest:
        build_manifest = json.loads(args.build_manifest.read_text())
        if (build_manifest.get('development') or
                build_manifest.get('result') != 'BUILD_PASS_NOT_PHYSICAL_EXECUTION' or
                build_manifest['binary']['sha256'] != hashlib.sha256(firmware.read_bytes()).hexdigest() or
                args.seconds != build_manifest['duration_seconds'] or
                args.cache_state != (3 if build_manifest['cache_requested'] else 0)):
            raise ValueError('frozen build identity/profile mismatch')
    if any(c in str(firmware) for c in '{}\n\r'):
        raise ValueError('unsupported firmware path')
    args.output.mkdir(parents=True, exist_ok=False)
    shutil.copy2(firmware, args.output / 'firmware.elf')
    if args.build_manifest:
        shutil.copy2(args.build_manifest, args.output / 'build-manifest.json')
    for suffix in ('aether_h743.map', 'CMakeCache.txt', 'compile_commands.json'):
        source = firmware.parent / suffix
        if source.exists():
            shutil.copy2(source, args.output / suffix)
    repo = Path(__file__).resolve().parents[4]
    revision = subprocess.check_output(['git', '-C', str(repo), 'rev-parse', 'HEAD'], text=True).strip()
    status = subprocess.check_output(['git', '-C', str(repo), 'status', '--porcelain'], text=True)
    (args.output / 'source-status.txt').write_text(status)
    (args.output / 'source-diff.patch').write_bytes(subprocess.check_output(['git', '-C', str(repo), 'diff', 'HEAD']))
    verifier_snapshot = args.output / 'verify-snapshot.py'
    if args.build_manifest:
        source_archive = args.build_manifest.resolve().parent / 'aether.tar'
        if hashlib.sha256(source_archive.read_bytes()).hexdigest() != build_manifest['source_archive_sha256']:
            raise ValueError('frozen source archive hash mismatch')
        with tarfile.open(source_archive) as archive:
            verifier_snapshot.write_bytes(archive.extractfile('qualification/physical/h743/workload/verify.py').read())
    else:
        shutil.copy2(Path(__file__).resolve().parents[1] / 'workload' / 'verify.py', verifier_snapshot)
    with tarfile.open(args.output / 'qualification-source.tar.gz', 'w:gz') as archive:
        fixture = Path(__file__).resolve().parents[1]
        for path in sorted(fixture.rglob('*')):
            if path.is_file() and '__pycache__' not in path.parts:
                archive.add(path, arcname=str(path.relative_to(repo)), recursive=False)
    with open('/tmp/aether-' + PROBE + '.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        port = serial.Serial()
        port.port = UART
        port.baudrate = 115200
        port.timeout = 0.1
        # Raspberry Pi Debugprobe CDC activates UART forwarding with DTR set.
        port.dtr = True
        port.rts = False
        port.exclusive = True
        port.open()
        port.reset_input_buffer()
        uid_guard = 'set uid [read_memory 0x1FF1E800 32 3]; if {[lindex $uid 0] != 0x00340017 || [lindex $uid 1] != 0x3033510a || [lindex $uid 2] != 0x31373838} {error "allocated silicon UID mismatch"}'
        commands = ['adapter serial ' + PROBE, 'transport select swd']
        command = [OPENOCD, '-f', 'interface/cmsis-dap.cfg']
        for item in commands:
            command += ['-c', item]
        command += ['-f', 'target/stm32h7x.cfg']
        for item in ['adapter speed 100', 'gdb_port disabled; tcl_port disabled; telnet_port disabled',
                     'reset_config srst_only srst_nogate connect_assert_srst',
                     'init', 'reset halt', uid_guard,
                     'adapter speed 1000', 'program {' + str(firmware) + '} verify',
                     'echo AETHER_FLASH_VERIFIED', 'reset run', 'shutdown']:
            command += ['-c', item]
        manifest = {'probe_serial': PROBE, 'uart': UART, 'firmware': str(firmware),
                    'firmware_sha256': hashlib.sha256(firmware.read_bytes()).hexdigest(),
                    'start_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
                    'timeout_seconds': args.timeout, 'command': command,
                    'source_revision': revision, 'source_clean': not bool(status),
                    'capture_script_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                    'verifier_sha256': hashlib.sha256(verifier_snapshot.read_bytes()).hexdigest(),
                    'firmware_source_revision': build_manifest['revision'] if build_manifest else None,
                    'scope': 'physical execution; exact source-to-binary correspondence requires separate build provenance'}
        (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
        with (args.output / 'flash.log').open('wb') as flash, (args.output / 'uart.bin').open('wb') as raw, (args.output / 'uart.jsonl').open('w') as events:
            process = subprocess.Popen(command, stdout=flash, stderr=subprocess.STDOUT)
            started = time.monotonic()
            last_checkpoint = started
            pending = bytearray()
            terminal = False
            workload_start = workload_stop = None
            start_count = stop_count = 0
            received = 0
            dirty_logs = False
            while time.monotonic() - started < args.timeout:
                data = port.read(4096)
                now = time.monotonic()
                if data:
                    received += len(data)
                    raw.write(data)
                    raw.flush()
                    dirty_logs = True
                    pending.extend(data)
                    while b'\n' in pending:
                        line, _, pending = pending.partition(b'\n')
                        text = line.decode('utf-8', errors='replace').rstrip('\r')
                        events.write(json.dumps({'elapsed_s': now - started, 'text': text}) + '\n')
                        print(text, flush=True)
                        terminal |= args.expect == text
                        if text.startswith('H743_START '):
                            start_count += 1
                            workload_start = now
                        if text.startswith('H743_STOP '):
                            stop_count += 1
                            workload_stop = now
                    events.flush()
                elif dirty_logs:
                    # Drain each UART burst before potentially slow disk sync.
                    # No receiver thread or additional staging queue is needed.
                    os.fsync(raw.fileno())
                    os.fsync(events.fileno())
                    dirty_logs = False
                if now - last_checkpoint >= 60:
                    events.write(json.dumps({'host_checkpoint_s': now - started, 'uart_bytes': received}) + '\n')
                    events.flush()
                    dirty_logs = True
                    print(f'UART capture checkpoint {now-started:.1f}s bytes={received}', flush=True)
                    last_checkpoint = now
                code = process.poll()
                if code is not None and code != 0:
                    break
                if terminal and code is not None:
                    break
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=10)
            port.close()
            raw.flush()
            events.flush()
            os.fsync(raw.fileno())
            os.fsync(events.fileno())
            flash.flush()
            verified = 'AETHER_FLASH_VERIFIED' in (args.output / 'flash.log').read_text(errors='replace')
            captured = (args.output / 'uart.bin').read_text(errors='replace')
            failed = any(marker in captured for marker in ('TERMINAL FAIL', 'H743_ALLOCATION_FAILURE', 'H743_FORMAT_FAILURE', 'H743_CLOCK_FAILURE', 'H743_BENCHMARK_FAILURE'))
            qualification = None
            qualification_error = None
            wall_elapsed = None if workload_start is None or workload_stop is None else workload_stop-workload_start
            if args.seconds is not None:
                import importlib.util
                spec = importlib.util.spec_from_file_location('h743_verify', verifier_snapshot)
                module = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(module)
                try:
                    qualification = module.verify(captured, args.seconds, args.cache_state)
                    if build_manifest and (qualification['revision'] != build_manifest['revision'] or
                                           qualification['platform'] != build_manifest['platform']):
                        raise ValueError('observed firmware identity does not match frozen build')
                except (ValueError, KeyError) as error:
                    qualification_error = str(error)
            if args.minimum_wall_seconds and (start_count != 1 or stop_count != 1 or wall_elapsed is None or wall_elapsed < args.minimum_wall_seconds + 2):
                qualification_error = 'minimum continuous host-observed workload duration not met'
            result = {'terminal_expected': terminal, 'flash_verified': verified,
                      'host_workload_elapsed_s': wall_elapsed, 'minimum_wall_seconds': args.minimum_wall_seconds,
                      'failure_marker': failed, 'qualification': qualification, 'qualification_error': qualification_error,
                      'flash_exit': process.returncode, 'elapsed_s': time.monotonic() - started,
                      'uart_bytes': received, 'end_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
                      'uart_sha256': hashlib.sha256((args.output / 'uart.bin').read_bytes()).hexdigest()}
            (args.output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
            print(json.dumps(result), flush=True)
            if not (verified and terminal and not failed and process.returncode == 0 and qualification_error is None):
                raise SystemExit(1)


if __name__ == '__main__':
    main()

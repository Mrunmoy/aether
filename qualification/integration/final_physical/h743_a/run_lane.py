#!/usr/bin/env python3
"""Supervise one H743-A lane: flash/capture, readiness, host load, verification."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import signal
import sys
import time


def stop(process):
    if process is not None and process.poll() is None:
        try:
            process.terminate()
        except ProcessLookupError:
            pass
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            try:
                process.kill()
            except ProcessLookupError:
                pass
            process.wait(timeout=5)


def interrupted(signum, frame):
    raise KeyboardInterrupt('supervisor termination')


def main():
    signal.signal(signal.SIGTERM, interrupted)
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build-dir', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--seconds', type=float, default=29700)
    p.add_argument('--recover-every', type=float, default=3600)
    p.add_argument('--samples', type=int, default=128)
    p.add_argument('--minimum-seconds', type=float, default=28800)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=False)
    here = Path(__file__).resolve().parent
    firmware = a.build_dir / 'build/zephyr/zephyr.elf'
    generated = a.build_dir / 'build/service/generated/echo_core.py'
    capture = a.out / 'capture'
    host = a.out / 'host'
    commands = {
        'capture': [sys.executable, str(here / 'flash_capture.py'), '--firmware', str(firmware),
                    '--build-manifest', str(a.build_dir / 'manifest.json'), '--out', str(capture),
                    '--seconds', str(int(a.seconds) + 180), '--stop-on-terminal'],
        'driver': [sys.executable, str(here / 'driver.py'), '--firmware', str(firmware),
                   '--generated', str(generated), '--out', str(host), '--recovery',
                   '--seconds', str(a.seconds), '--samples', str(a.samples),
                   '--recover-every', str(a.recover_every)],
        'verify': [sys.executable, str(here / 'verify.py'), '--capture', str(capture),
                   '--host', str(host), '--minimum-seconds', str(a.minimum_seconds if a.seconds else 0),
                   '--output', str(a.out / 'verification.json')]}
    manifest = dict(commands=commands, start_monotonic=time.monotonic(),
        source_hashes={name: hashlib.sha256((here / name).read_bytes()).hexdigest()
                       for name in ('run_lane.py', 'flash_capture.py', 'driver.py', 'protocol.py', 'verify.py')})
    (a.out / 'lane-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    capture_process = driver_process = None
    try:
        with (a.out / 'capture-process.log').open('w') as capture_log, (a.out / 'driver-process.log').open('w') as driver_log:
            capture_process = subprocess.Popen(commands['capture'], stdout=capture_log, stderr=subprocess.STDOUT)
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline:
                if capture_process.poll() is not None:
                    raise RuntimeError('capture exited before USB readiness')
                events = capture / 'uart.jsonl'
                if events.exists() and any(json.loads(line).get('text') == 'AETHER_NATIVE_USB_READY'
                                           for line in events.read_text().splitlines() if line.endswith('}')):
                    break
                time.sleep(.1)
            else:
                raise TimeoutError('firmware USB readiness timeout')
            # Firmware readiness precedes host udev node creation.
            device = Path('/dev/serial/by-id/usb-Aether_Aether_H743-A_Qualification_383033510E00170035-if00')
            deadline = time.monotonic() + 10
            while not device.exists() and time.monotonic() < deadline:
                time.sleep(.05)
            if not device.exists():
                raise TimeoutError('native USB endpoint enumeration timeout')
            driver_process = subprocess.Popen(commands['driver'], stdout=driver_log, stderr=subprocess.STDOUT)
            deadline = time.monotonic() + a.seconds + 90
            while driver_process.poll() is None:
                code = capture_process.poll()
                if code is not None and code != 0:
                    raise RuntimeError('UART capture failed during host workload')
                if time.monotonic() > deadline:
                    raise TimeoutError('host workload deadline')
                time.sleep(.2)
            if driver_process.returncode != 0:
                raise RuntimeError('host workload failed')
            if capture_process.wait(timeout=10) != 0:
                raise RuntimeError('UART capture terminal failure')
        with (a.out / 'verification-process.log').open('w') as log:
            subprocess.run(commands['verify'], stdout=log, stderr=subprocess.STDOUT, check=True, timeout=30)
        (a.out / 'COMPLETE.json').write_text(json.dumps(dict(status='PASS', stop_monotonic=time.monotonic()), indent=2) + '\n')
    except BaseException as error:
        (a.out / 'FAILED.json').write_text(json.dumps(dict(error=repr(error), monotonic=time.monotonic()), indent=2) + '\n')
        raise
    finally:
        try:
            stop(driver_process)
        finally:
            stop(capture_process)

if __name__ == '__main__':
    main()

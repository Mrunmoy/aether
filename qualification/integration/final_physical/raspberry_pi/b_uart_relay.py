#!/usr/bin/env python3
"""Explicit H743-B flash and finite Pi UART relay; requires exclusive B handoff."""
import argparse
import fcntl
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import select
import shutil
import subprocess
import termios
import time
import tty

PROBE = 'E660C0D1C78B2E32'
UART = '/dev/serial/by-id/usb-Raspberry_Pi_Debugprobe_on_Pico__CMSIS-DAP__'+PROBE+'-if01'
OPENOCD = '/nix/store/5ckgr2n99vblxvy8sprpgrb5wgbalzrn-openocd-0.12.0/bin/openocd'


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', choices=['pi2b', 'pi3b'], required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    build = args.build.resolve()
    manifest = json.loads((build/'manifest.json').read_text())
    firmware = Path(manifest['binary']['path'])
    if (manifest['published_version'] != '0.1.0' or manifest['platform'] != 'uart' or
            digest(firmware) != manifest['binary']['sha256']):
        raise ValueError('published UART build identity mismatch')
    if any(c in str(firmware) for c in '{}\r\n'):
        raise ValueError('unsupported firmware path')
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    shutil.copy2(build/'manifest.json', out/'build-manifest.json')
    shutil.copy2(firmware, out/'firmware.elf')
    spec = importlib.util.spec_from_file_location('preserved_uart_driver', build/'source/qualification/physical/h743/transport/driver.py')
    driver = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(driver)
    command = [OPENOCD, '-f', 'interface/cmsis-dap.cfg', '-c', 'adapter serial '+PROBE,
               '-c', 'transport select swd', '-f', 'target/stm32h7x.cfg']
    for value in ['adapter speed 100', 'gdb_port disabled; tcl_port disabled; telnet_port disabled',
                  'reset_config srst_only srst_nogate connect_assert_srst', 'init', 'reset halt',
                  'set uid [read_memory 0x1FF1E800 32 3]; if {[lindex $uid 0] != 0x00340017 || [lindex $uid 1] != 0x3033510a || [lindex $uid 2] != 0x31373838} {error "allocated silicon UID mismatch"}',
                  'adapter speed 1000', 'program {'+str(firmware)+'} verify',
                  'echo AETHER_FLASH_VERIFIED', 'reset run', 'shutdown']:
        command += ['-c', value]
    identity = dict(host=args.host, probe=PROBE, uart=UART, flash_argv=command,
                    firmware_sha256=digest(firmware), relay_sha256=digest(__file__),
                    build_manifest_sha256=digest(build/'manifest.json'),
                    driver_sha256=digest(build/'source/qualification/physical/h743/transport/driver.py'),
                    generated_sha256=digest(build/'firmware/transport/generated/echo_core.py'))
    (out/'manifest.json').write_text(json.dumps(identity, indent=2)+'\n')
    with open('/tmp/aether-'+PROBE+'.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        flash = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=45)
        (out/'flash.log').write_bytes(flash.stdout)
        if flash.returncode or b'AETHER_FLASH_VERIFIED' not in flash.stdout:
            raise RuntimeError('allocated B flash/UID verification failed')
        fd = os.open(UART, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        previous = None
        process = None
        sent = received = 0
        started = time.monotonic_ns()
        with (out/'pi-client.json').open('wb') as errors, (out/'tx.bin').open('wb') as tx, (out/'rx.bin').open('wb') as rx:
            try:
                fcntl.ioctl(fd, termios.TIOCEXCL)
                previous = termios.tcgetattr(fd)
                tty.setraw(fd)
                setting = termios.tcgetattr(fd)
                setting[4] = setting[5] = termios.B115200
                setting[2] &= ~(termios.CSIZE | termios.PARENB | termios.CSTOPB | getattr(termios, 'CRTSCTS', 0))
                setting[2] |= termios.CS8 | termios.CLOCAL | termios.CREAD
                termios.tcsetattr(fd, termios.TCSANOW, setting)
                driver.assert_dtr(fd)
                termios.tcflush(fd, termios.TCIFLUSH)
                process = subprocess.Popen(['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=10', args.host,
                                            'python3 /tmp/aether-final-physical/b-uart-client/b_uart_client.py'],
                                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors)
                os.set_blocking(process.stdin.fileno(), False)
                os.set_blocking(process.stdout.fileno(), False)
                to_board, to_pi = bytearray(), bytearray()
                while process.poll() is None:
                    if time.monotonic_ns()-started > 60_000_000_000:
                        raise TimeoutError('finite UART relay timeout')
                    ready, _, _ = select.select([fd, process.stdout], [], [], .01)
                    if process.stdout in ready:
                        to_board.extend(os.read(process.stdout.fileno(), 4096))
                    if fd in ready:
                        to_pi.extend(os.read(fd, 4096))
                    if len(to_board) > 16384 or len(to_pi) > 16384:
                        raise RuntimeError('relay byte budget exceeded')
                    if to_board:
                        try:
                            count = os.write(fd, to_board)
                            tx.write(to_board[:count]); tx.flush()
                            del to_board[:count]; sent += count
                        except BlockingIOError:
                            pass
                    if to_pi:
                        try:
                            count = os.write(process.stdin.fileno(), to_pi)
                            rx.write(to_pi[:count]); rx.flush()
                            del to_pi[:count]; received += count
                        except BlockingIOError:
                            pass
                if process.wait() != 0 or to_board or to_pi:
                    raise RuntimeError('Pi client failed or relay data not drained')
                errors.flush(); os.fsync(tx.fileno()); os.fsync(rx.fileno())
                result = json.loads((out/'pi-client.json').read_text())
                if not (result['status'] == 'passed' and sent == result['total_host_tx_bytes'] and
                        received == result['total_host_rx_bytes_including_terminal']):
                    raise RuntimeError('Pi/UART byte accounting mismatch')
                summary = dict(passed=True, host=args.host, elapsed_ns=time.monotonic_ns()-started,
                               pi_to_uart_bytes=sent, uart_to_pi_bytes=received,
                               tx_sha256=digest(out/'tx.bin'), rx_sha256=digest(out/'rx.bin'),
                               topology='Pi -> SSH stdio -> Ubuntu -> H743-B probe UART')
                (out/'relay.json').write_text(json.dumps(summary, indent=2)+'\n')
                print(json.dumps(summary))
            except BaseException as error:
                (out/'failure.json').write_text(json.dumps(dict(error=repr(error), sent=sent, received=received))+'\n')
                raise
            finally:
                if process is not None and process.poll() is None:
                    process.kill(); process.wait(timeout=10)
                try:
                    if previous is not None:
                        termios.tcsetattr(fd, termios.TCSANOW, previous)
                finally:
                    os.close(fd)


if __name__ == '__main__':
    main()

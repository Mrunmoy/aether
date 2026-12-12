#!/usr/bin/env python3
"""Run independently qualified workloads concurrently and retain supervisor evidence."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--spec', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    spec = json.loads(args.spec.read_text())
    assert spec['minimum_seconds'] >= 28800
    assert spec['watchdog_seconds'] > spec['minimum_seconds']
    assert spec['workloads'] and len({item['name'] for item in spec['workloads']}) == len(spec['workloads'])
    args.output.mkdir(parents=True, exist_ok=False)
    (args.output / 'spec.json').write_text(json.dumps(spec, indent=2) + '\n')
    for item in spec['inputs']:
        assert hashlib.sha256(Path(item['path']).read_bytes()).hexdigest() == item['sha256'], item['path']
    started = time.monotonic_ns()
    processes = []
    records = []
    interrupted = False
    def stop(signum, frame):
        nonlocal interrupted
        interrupted = True
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    try:
        for item in spec['workloads']:
            log = (args.output / (item['name'] + '.log')).open('wb')
            process = subprocess.Popen(item['argv'], cwd=item.get('cwd'), stdout=log,
                                       stderr=subprocess.STDOUT, start_new_session=True)
            processes.append((item, process, log, time.monotonic_ns()))
        while processes:
            now = time.monotonic_ns()
            if interrupted or now - started > spec['watchdog_seconds'] * 1_000_000_000:
                raise RuntimeError('campaign interrupted or watchdog expired')
            active = []
            for item, process, log, launch in processes:
                code = process.poll()
                if code is None:
                    active.append((item, process, log, launch))
                else:
                    log.close()
                    records.append(dict(name=item['name'], returncode=code,
                                        observed_seconds=(now-launch)/1e9))
            processes = active
            checkpoint = dict(elapsed_seconds=(now-started)/1e9,
                              active=[item['name'] for item, _, _, _ in active], completed=records)
            with (args.output / 'checkpoints.jsonl').open('a') as log:
                log.write(json.dumps(checkpoint, sort_keys=True) + '\n')
                log.flush()
                os.fsync(log.fileno())
            print(json.dumps(checkpoint, sort_keys=True), flush=True)
            if any(record['returncode'] != 0 for record in records):
                raise RuntimeError('workload failed; preserve failed campaign')
            if active:
                time.sleep(30)
        if any(record['observed_seconds'] < spec['minimum_seconds'] for record in records):
            raise RuntimeError('workload exited before minimum campaign duration')
        result = dict(processes_passed=True, elapsed_seconds=(time.monotonic_ns()-started)/1e9,
                      workloads=records, qualification='pending independent workload verification')
        (args.output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    except BaseException as error:
        (args.output / 'failure.json').write_text(json.dumps(dict(error=repr(error),
            elapsed_seconds=(time.monotonic_ns()-started)/1e9, completed=records), indent=2) + '\n')
        raise
    finally:
        for _, process, log, _ in processes:
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait()
            log.close()


if __name__ == '__main__':
    main()

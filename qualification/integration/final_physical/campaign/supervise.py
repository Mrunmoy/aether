#!/usr/bin/env python3
"""Supervise concurrent workloads; duration gates use confirmed-alive lower bounds."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess
import time


POLL_SECONDS = 30
CLEANUP_SECONDS = 10


def cleanup(processes):
    """Clean active/failed groups; never signal an already accepted completion."""
    outcomes = []
    for entry in processes:
        process = entry['process']
        if entry.get('accepted_completion', False):
            outcomes.append(dict(name=entry['item']['name'],
                                 skipped='already successfully finalized',
                                 returncode=process.returncode, errors=[]))
            continue
        outcome = {'name': entry['item']['name'], 'errors': []}
        try:
            try:
                os.killpg(process.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                process.wait(timeout=CLEANUP_SECONDS)
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(process.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                process.wait(timeout=CLEANUP_SECONDS)
            outcome['returncode'] = process.returncode
        except Exception as error:
            # A cleanup problem in one group must not strand the other workloads.
            outcome['errors'].append(repr(error))
        finally:
            entry['log'].close()
        outcomes.append(outcome)
    return outcomes


def supervise(spec, output):
    if spec['minimum_seconds'] < 28800:
        raise ValueError('minimum duration must be at least eight hours')
    if spec['watchdog_seconds'] <= spec['minimum_seconds']:
        raise ValueError('watchdog must exceed minimum duration')
    workloads = spec['workloads']
    if not workloads or len({item['name'] for item in workloads}) != len(workloads):
        raise ValueError('workload names must be nonempty and unique')
    output.mkdir(parents=True, exist_ok=False)
    (output / 'spec.json').write_text(json.dumps(spec, indent=2) + '\n')
    started = time.monotonic_ns()
    processes = []
    records = []
    interrupted = False
    minimum_ns = int(spec['minimum_seconds'] * 1_000_000_000)
    watchdog_ns = int(spec['watchdog_seconds'] * 1_000_000_000)

    def stop(signum, frame):
        nonlocal interrupted
        interrupted = True

    previous_handlers = {number: signal.getsignal(number)
                         for number in (signal.SIGTERM, signal.SIGINT)}
    for number in previous_handlers:
        signal.signal(number, stop)
    try:
        initial = dict(supervisor_pid=os.getpid(), phase='initializing',
                       monotonic_ns=started, elapsed_seconds=0, active=[], completed=[])
        with (output / 'checkpoints.jsonl').open('a') as log:
            log.write(json.dumps(initial, sort_keys=True) + '\n')
            log.flush()
            os.fsync(log.fileno())
        print(json.dumps(initial, sort_keys=True), flush=True)
        for item in spec['inputs']:
            if hashlib.sha256(Path(item['path']).read_bytes()).hexdigest() != item['sha256']:
                raise ValueError('input hash mismatch: ' + item['path'])
        for item in workloads:
            if interrupted:
                raise RuntimeError('campaign interrupted during launch')
            log = (output / (item['name'] + '.log')).open('wb')
            try:
                process = subprocess.Popen(item['argv'], cwd=item.get('cwd'), stdout=log,
                                           stderr=subprocess.STDOUT, start_new_session=True)
            except BaseException:
                log.close()
                raise
            # This is an upper bound on process start, never a claimed workload-ready time.
            processes.append(dict(item=item, process=process, log=log,
                                  launch_completed_ns=time.monotonic_ns(),
                                  last_alive_ns=None, complete=False, accepted_completion=False))
        while any(not entry['complete'] for entry in processes):
            now = time.monotonic_ns()
            if interrupted or now - started > watchdog_ns:
                raise RuntimeError('campaign interrupted or watchdog expired')
            for entry in processes:
                if entry['complete']:
                    continue
                poll_started = time.monotonic_ns()
                code = entry['process'].poll()
                if code is None:
                    # A live poll proves existence at least as late as the time before poll.
                    entry['last_alive_ns'] = poll_started
                    continue
                observed_exit = time.monotonic_ns()
                entry['complete'] = True
                entry['log'].close()
                last_alive = entry['last_alive_ns']
                confirmed_ns = (max(0, last_alive - entry['launch_completed_ns'])
                                if last_alive is not None else 0)
                record = dict(name=entry['item']['name'], returncode=code,
                              launch_completed_monotonic_ns=entry['launch_completed_ns'],
                              last_confirmed_alive_monotonic_ns=last_alive,
                              exit_observed_monotonic_ns=observed_exit,
                              confirmed_alive_seconds=confirmed_ns / 1e9,
                              observed_seconds=(observed_exit-entry['launch_completed_ns']) / 1e9)
                records.append(record)
                if code != 0:
                    raise RuntimeError('workload failed: ' + record['name'])
                if confirmed_ns < minimum_ns:
                    raise RuntimeError('workload exited before confirmed minimum duration: '
                                       + record['name'])
                entry['accepted_completion'] = True
            checkpoint = dict(supervisor_pid=os.getpid(), monotonic_ns=time.monotonic_ns(),
                              elapsed_seconds=(time.monotonic_ns()-started) / 1e9,
                              active=[entry['item']['name'] for entry in processes
                                      if not entry['complete']], completed=records)
            with (output / 'checkpoints.jsonl').open('a') as log:
                log.write(json.dumps(checkpoint, sort_keys=True) + '\n')
                log.flush()
                os.fsync(log.fileno())
            print(json.dumps(checkpoint, sort_keys=True), flush=True)
            if checkpoint['active']:
                time.sleep(POLL_SECONDS)
        if interrupted or time.monotonic_ns() - started > watchdog_ns:
            raise RuntimeError('campaign interrupted or watchdog expired')
        overlap_start = max(record['launch_completed_monotonic_ns'] for record in records)
        overlap_end = min(record['last_confirmed_alive_monotonic_ns'] for record in records)
        overlap_ns = max(0, overlap_end-overlap_start)
        if overlap_ns < minimum_ns:
            raise RuntimeError('confirmed concurrent overlap is shorter than minimum duration')
        result = dict(supervisor_pid=os.getpid(), processes_passed=True, elapsed_seconds=(time.monotonic_ns()-started) / 1e9,
                      supervisor_started_monotonic_ns=started,
                      overlap_start_upper_bound_monotonic_ns=overlap_start,
                      overlap_end_lower_bound_monotonic_ns=overlap_end,
                      confirmed_overlap_seconds=overlap_ns / 1e9,
                      workloads=records,
                      qualification='pending independent workload verification; process liveness '
                                    'does not prove workload progress or readiness')
        (output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
        return result
    except BaseException as error:
        outcomes = cleanup(processes)
        failure = dict(supervisor_pid=os.getpid(), error=repr(error), elapsed_seconds=(time.monotonic_ns()-started) / 1e9,
                       completed=records, cleanup=outcomes,
                       launched=[dict(name=entry['item']['name'],
                                      launch_completed_monotonic_ns=entry['launch_completed_ns'],
                                      last_confirmed_alive_monotonic_ns=entry['last_alive_ns'])
                                 for entry in processes])
        (output / 'failure.json').write_text(json.dumps(failure, indent=2) + '\n')
        raise
    finally:
        for entry in processes:
            entry['log'].close()
        for number, handler in previous_handlers.items():
            signal.signal(number, handler)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--spec', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    supervise(json.loads(args.spec.read_text()), args.output)


if __name__ == '__main__':
    main()

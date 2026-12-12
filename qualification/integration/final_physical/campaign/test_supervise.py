"""Simulated-clock tests: never spawn a process or access hardware/network."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import signal
import subprocess
import tempfile
import unittest
from unittest.mock import patch


SPEC = importlib.util.spec_from_file_location('campaign_supervisor',
                                             Path(__file__).with_name('supervise.py'))
supervisor = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(supervisor)


class Clock:
    def __init__(self):
        self.now = 0
        self.after_sleep = None

    def monotonic_ns(self):
        return self.now * 1_000_000_000

    def sleep(self, seconds):
        self.now += seconds
        if self.after_sleep:
            self.after_sleep()


class Process:
    def __init__(self, clock, pid, duration, code=0, ignore_term=False):
        self.clock, self.pid = clock, pid
        self.exits = clock.now + duration
        self.code, self.ignore_term = code, ignore_term
        self.returncode = None
        self.wait_calls = []

    def poll(self):
        if self.returncode is None and self.clock.now >= self.exits:
            self.returncode = self.code
        return self.returncode

    def wait(self, timeout):
        self.wait_calls.append(timeout)
        if self.poll() is None:
            raise subprocess.TimeoutExpired('simulated', timeout)
        return self.returncode


class SupervisorTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix='aether-supervisor-test-')
        self.addCleanup(self.directory.cleanup)
        self.output = Path(self.directory.name) / 'result'
        self.clock = Clock()
        self.processes = []
        self.kills = []
        self.handlers = {}
        self.missing_groups = set()
        self.launches = [(28831, 0, 0, False), (28831, 0, 0, False)]
        self.fail_launch = None
        self.opened_logs = []

        def popen(argv, **kwargs):
            index = len(self.processes)
            self.opened_logs.append(kwargs['stdout'])
            if index == self.fail_launch:
                raise OSError('simulated launch failure')
            duration, code, delay, ignore_term = self.launches[index]
            self.clock.now += delay
            process = Process(self.clock, 1000 + index, duration, code, ignore_term)
            self.processes.append(process)
            self.assertTrue(kwargs['start_new_session'])
            return process

        def killpg(pid, number):
            self.kills.append((pid, number))
            if pid in self.missing_groups:
                raise ProcessLookupError('simulated exit race')
            process = next(value for value in self.processes if value.pid == pid)
            if process.poll() is None and not (number == signal.SIGTERM and process.ignore_term):
                process.returncode = -number

        patches = [patch.object(supervisor, 'time', self.clock),
                   patch.object(supervisor.subprocess, 'Popen', popen),
                   patch.object(supervisor.os, 'killpg', killpg),
                   patch.object(supervisor.os, 'fsync', lambda fd: None),
                   patch.object(supervisor.signal, 'getsignal', lambda number: signal.SIG_DFL),
                   patch.object(supervisor.signal, 'signal',
                                lambda number, handler: self.handlers.__setitem__(number, handler))]
        for item in patches:
            item.start()
            self.addCleanup(item.stop)

    def run_supervisor(self):
        spec = dict(minimum_seconds=28800, watchdog_seconds=30120, inputs=[],
                    workloads=[dict(name='one', argv=['not-executed']),
                               dict(name='two', argv=['not-executed'])])
        with contextlib.redirect_stdout(io.StringIO()):
            return supervisor.supervise(spec, self.output)

    def failure(self):
        self.assertFalse((self.output / 'result.json').exists())
        return json.loads((self.output / 'failure.json').read_text())

    def test_poll_rounding_cannot_accept_premature_success(self):
        self.launches[0] = (28780, 0, 0, False)
        with self.assertRaisesRegex(RuntimeError, 'confirmed minimum duration'):
            self.run_supervisor()
        result = self.failure()
        self.assertEqual(self.clock.now, 28800)
        self.assertEqual(result['completed'][0]['observed_seconds'], 28800)
        self.assertEqual(result['completed'][0]['confirmed_alive_seconds'], 28770)
        self.assertIn((1001, signal.SIGTERM), self.kills)

    def test_early_clean_exit_stops_other_workload_immediately(self):
        self.launches[0] = (1, 0, 0, False)
        with self.assertRaisesRegex(RuntimeError, 'confirmed minimum duration'):
            self.run_supervisor()
        self.assertEqual(self.clock.now, 30)
        self.assertEqual(len(self.failure()['cleanup']), 2)
        self.assertEqual(self.processes[1].returncode, -signal.SIGTERM)

    def test_individual_duration_does_not_prove_overlap(self):
        self.launches[1] = (28831, 0, 60, False)
        with self.assertRaisesRegex(RuntimeError, 'concurrent overlap'):
            self.run_supervisor()
        records = self.failure()['completed']
        self.assertTrue(all(row['confirmed_alive_seconds'] >= 28800 for row in records))
        start = max(row['launch_completed_monotonic_ns'] for row in records)
        end = min(row['last_confirmed_alive_monotonic_ns'] for row in records)
        self.assertEqual((end-start) / 1e9, 28770)

    def test_simultaneous_success_retains_exact_conservative_bounds(self):
        result = self.run_supervisor()
        self.assertEqual(result['confirmed_overlap_seconds'], 28830)
        self.assertEqual(result['overlap_start_upper_bound_monotonic_ns'], 0)
        self.assertEqual(result['overlap_end_lower_bound_monotonic_ns'], 28830_000_000_000)
        self.assertEqual(result['workloads'][0]['exit_observed_monotonic_ns'], 28860_000_000_000)
        self.assertFalse((self.output / 'failure.json').exists())
        self.assertEqual(self.kills, [])
        self.assertTrue(all(log.closed for log in self.opened_logs))

    def test_later_failure_does_not_signal_previously_accepted_group(self):
        self.launches = [(28831, 0, 0, False), (28900, 7, 0, False)]
        with self.assertRaisesRegex(RuntimeError, 'workload failed'):
            self.run_supervisor()
        outcomes = self.failure()['cleanup']
        self.assertEqual(outcomes[0]['skipped'], 'already successfully finalized')
        self.assertFalse(any(pid == 1000 for pid, number in self.kills))
        self.assertIn((1001, signal.SIGTERM), self.kills)

    def test_initial_checkpoint_records_supervisor_pid(self):
        self.run_supervisor()
        first = json.loads((self.output / 'checkpoints.jsonl').read_text().splitlines()[0])
        self.assertEqual(first['supervisor_pid'], supervisor.os.getpid())
        self.assertEqual(first['phase'], 'initializing')
        self.assertEqual(first['monotonic_ns'], 0)

    def test_exit_race_does_not_skip_other_group_cleanup(self):
        self.launches[0] = (0, 7, 0, False)
        self.missing_groups.add(1000)
        with self.assertRaisesRegex(RuntimeError, 'workload failed'):
            self.run_supervisor()
        result = self.failure()
        self.assertEqual(result['completed'][0]['returncode'], 7)
        self.assertEqual(len(result['cleanup']), 2)
        self.assertTrue(all(not item['errors'] for item in result['cleanup']))
        self.assertIn((1001, signal.SIGTERM), self.kills)

    def test_interruption_cleans_all_groups_and_restores_handlers(self):
        self.clock.after_sleep = lambda: self.handlers[signal.SIGTERM](signal.SIGTERM, None)
        with self.assertRaisesRegex(RuntimeError, 'interrupted'):
            self.run_supervisor()
        self.assertEqual(len(self.failure()['cleanup']), 2)
        self.assertTrue(all(process.returncode == -signal.SIGTERM for process in self.processes))
        self.assertTrue(all(handler == signal.SIG_DFL for handler in self.handlers.values()))

    def test_watchdog_cleans_all_groups(self):
        self.launches = [(999999, 0, 0, False), (999999, 0, 0, False)]
        with self.assertRaisesRegex(RuntimeError, 'watchdog expired'):
            self.run_supervisor()
        self.assertEqual(self.clock.now, 30150)
        self.assertEqual(len(self.failure()['cleanup']), 2)

    def test_cleanup_escalates_with_bounded_waits(self):
        self.launches = [(0, 1, 0, False), (999999, 0, 0, True)]
        with self.assertRaisesRegex(RuntimeError, 'workload failed'):
            self.run_supervisor()
        self.assertIn((1001, signal.SIGKILL), self.kills)
        self.assertEqual(self.processes[1].wait_calls, [10, 10])
        self.assertEqual(self.failure()['cleanup'][1]['returncode'], -signal.SIGKILL)

    def test_launch_failure_closes_new_log_and_cleans_started_process(self):
        self.fail_launch = 1
        with self.assertRaisesRegex(OSError, 'launch failure'):
            self.run_supervisor()
        self.assertEqual(len(self.failure()['cleanup']), 1)
        self.assertTrue(all(log.closed for log in self.opened_logs))


if __name__ == '__main__':
    unittest.main()

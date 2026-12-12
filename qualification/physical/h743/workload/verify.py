#!/usr/bin/env python3
"""Check physical runner terminal arithmetic; never substitutes for binary/probe provenance."""
import argparse
import math
from pathlib import Path

def verify(text, seconds, expected_cache_state=None):
    rows = [line for line in text.splitlines() if line.startswith('H743_TERMINAL ')]
    if len(rows) != 1:
        raise ValueError('one terminal record required')
    fields = dict(word.split('=', 1) for word in rows[0].split()[1:])
    starts = [line for line in text.splitlines() if line.startswith('H743_START ')]
    stops = [line for line in text.splitlines() if line.startswith('H743_STOP ')]
    if len(starts) != 1 or len(stops) != 1 or not (text.index(starts[0]) < text.index(stops[0]) < text.index(rows[0])):
        raise ValueError('one ordered workload start/stop pair required')
    start = dict(word.split('=', 1) for word in starts[0].split()[1:])
    stop = dict(word.split('=', 1) for word in stops[0].split()[1:])
    for key in ('platform', 'revision', 'requested_seconds', 'tick_hz'):
        if start[key] != fields[key] or stop[key] != fields[key]:
            raise ValueError('start/stop metadata mismatch')
    if int(start['start_tick']) < 0 or int(stop['stop_tick']) - int(start['start_tick']) != int(fields['elapsed_ticks']) or stop['elapsed_ticks'] != fields['elapsed_ticks']:
        raise ValueError('start/stop tick accounting')
    def value(key):
        result = int(fields[key])
        if result < 0:
            raise ValueError(key)
        return result
    if value('fault_line') != 0 or value('requested_seconds') != seconds or value('tick_hz') <= 0:
        raise ValueError('terminal configuration/failure')
    if value('elapsed_ticks') < seconds * value('tick_hz'):
        raise ValueError('duration not met')
    if value('cache_state') > 3 or value('cpu_hz') == 0 or value('cache_state') != value('expected_cache_state'):
        raise ValueError('cache/clock state')
    if expected_cache_state is not None and value('cache_state') != expected_cache_state:
        raise ValueError('cache state differs from build profile')
    for role in ('client', 'server'):
        if value(role + '_stack_unused') > value(role + '_stack_capacity'):
            raise ValueError('stack measurement bounds')
    cpu_total, cpu_idle = value('cpu_tick_samples'), value('cpu_idle_tick_samples')
    if cpu_total == 0 or cpu_idle > cpu_total or value('cpu_nonidle_ppm') != (cpu_total - cpu_idle) * 1000000 // cpu_total:
        raise ValueError('CPU tick-sample accounting')
    fields['wall_duration_scope'] = 'Firmware ticks alone do not establish physical wall duration. Independent host-monotonic START-to-STOP capture and conservative reception margin are required for endurance acceptance.'
    fields['cpu_tick_sampled_nonidle_fraction'] = (cpu_total - cpu_idle) / cpu_total
    fields['cpu_tick_sample_scope'] = ('Actual SysTick sampled preempted-context residency estimate; not exact CPU utilization. '
                                      'Includes the workload observation window and checkpoint reporting; excludes initial primitive benchmark. '
                                      'Interrupt service time, sample phase aliasing, and 1 ms granularity limit interpretation.')
    rounds = value('rounds')
    if not rounds:
        raise ValueError('no rounds')
    factors = dict(submitted=4, handlers=4, responded=2, cancelled=1, expired=1, late=2,
        request_full=1, response_full=1, response_retries=1, short_outputs=2,
        endpoint_registrations=2, endpoint_removals=2, stale_endpoints=2, coalesced=1,
        publications=2, deliveries=3, subscriber_rejections=1, payload_checks=3,
        resources_registered=2, borrows=4, lease_releases=3, transfers=1,
        retire_denied=1, retired=1, reclaims=2, reclaim_retries=1)
    for key, factor in factors.items():
        if value(key) != factor * rounds:
            raise ValueError(f'{key}: {value(key)} != {factor} * {rounds}')
    for key in ('client_steps', 'server_steps', 'native_signals', 'timer_events', 'irq_events', 'isr_notifications'):
        if value(key) == 0:
            raise ValueError(f'{key} not exercised')
    if any(marker in text for marker in ('H743_ALLOCATION_FAILURE', 'H743_FORMAT_FAILURE',
            'H743_CLOCK_FAILURE', 'H743_BENCHMARK_FAILURE', 'H743_CACHE_FAILURE', 'H743_CPU_SAMPLE_FAILURE', 'AETHER H743 TERMINAL FAIL')):
        raise ValueError('runner failure marker')
    samples = [dict(word.split('=', 1) for word in row.split()[1:])
               for row in text.splitlines() if row.startswith('H743_SAMPLE ')]
    if len(samples) != 128 or [int(row['index']) for row in samples] != list(range(128)):
        raise ValueError('benchmark sample inventory')
    distributions = {}
    for metric in ('channel_cycles', 'native_queue_cycles', 'endpoint_cycles', 'native_notify_cycles'):
        values = sorted(int(row[metric]) for row in samples)
        if values[0] <= 0 or values[-1] > 0xffffffff:
            raise ValueError('invalid cycle sample')
        distributions[metric] = {name: values[math.ceil(len(values) * q) - 1]
                                for name, q in [('p50', .50), ('p95', .95), ('p99', .99), ('max', 1)]}
    fields['same_task_cycles_nearest_rank'] = distributions
    def records(prefix):
        return [dict(word.split('=', 1) for word in row.split()[1:])
                for row in text.splitlines() if row.startswith(prefix + ' ')]
    metrics = records('H743_METRICS')
    if len(metrics) != 1:
        raise ValueError('one timing metrics record required')
    metrics = {key: int(number) for key, number in metrics[0].items()}
    if any(number < 0 for number in metrics.values()):
        raise ValueError('negative timing metric')
    rpc = records('H743_RPC_SAMPLE')
    fanout = records('H743_FANOUT_SAMPLE')
    expected = min(128, rounds * 2)
    for rows, name in ((rpc, 'rpc'), (fanout, 'fanout')):
        if metrics[name + '_count'] != rounds * 2 or metrics[name + '_samples'] != expected:
            raise ValueError(name + ' timing count')
        if len(rows) != expected or [int(row['index']) for row in rows] != list(range(expected)):
            raise ValueError(name + ' raw sample inventory')
        raw = [int(row['cycles']) for row in rows]
        if min(raw) <= 0 or max(raw) > metrics[name + '_max_cycles'] or max(raw) > 0xffffffff:
            raise ValueError(name + ' cycle sample bounds')
        if metrics[name + '_cycles'] < sum(raw) or metrics[name + '_cycles'] < metrics[name + '_max_cycles']:
            raise ValueError(name + ' cycle total')
    if len({row['request_id'] for row in rpc}) != len(rpc):
        raise ValueError('duplicate timed request')
    if any(int(row['elapsed_ticks']) > metrics['rpc_max_ticks'] for row in rpc):
        raise ValueError('RPC tick span')
    # Tick quantization permits nearly one extra tick. Enforce less than one
    # full 32-bit DWT revolution before interpreting unsigned cycle deltas.
    if (metrics['rpc_max_ticks'] + 1) * value('cpu_hz') >= (1 << 32) * value('tick_hz'):
        raise ValueError('RPC cycle wrap interval not bounded')
    for index, row in enumerate(fanout):
        if (int(row['delivered']), int(row['rejected'])) != ((2, 0) if index % 2 == 0 else (1, 1)):
            raise ValueError('fanout outcome sequence')
    def distribution(raw):
        raw = sorted(raw)
        return {name: raw[math.ceil(len(raw) * q) - 1]
                for name, q in [('p50', .50), ('p95', .95), ('p99', .99), ('max', 1)]}
    fields['first_successful_rpc_rtt_ticks_nearest_rank'] = distribution([int(row['elapsed_ticks']) for row in rpc])
    fields['first_successful_rpc_observed_cycles_nearest_rank'] = distribution([int(row['cycles']) for row in rpc])
    fields['first_publish_call_cycles_nearest_rank'] = {
        'two_deliveries': distribution([int(row['cycles']) for row in fanout if row['rejected'] == '0']),
        'one_delivery_one_full': distribution([int(row['cycles']) for row in fanout if row['rejected'] == '1'])}
    fields['timing_totals'] = metrics
    elapsed = value('elapsed_ticks') / value('tick_hz')
    fields['observed_rates_per_second'] = {
        'successful_rpc_replies': value('responded') / elapsed,
        'represented_shared_buffer_deliveries': value('deliveries') / elapsed,
        'represented_shared_buffer_bytes_validated': value('payload_checks') * 64 / elapsed,
        'unique_payload_bytes_generated': rounds * 64 / elapsed}
    fields['source_derived_logical_bytes'] = {
        'rpc_channel_send_receive': rounds * 512,
        'rpc_local_framing_completion_collection_including_full_attempt': rounds * 182,
        'publication_descriptor_send_receive': rounds * 240,
        'publication_payload_copies': 0,
        'same_task_primitive_channel_per_sample': 64,
        'same_task_native_queue_per_sample': 64}
    fields['protected_step_elapsed_cycle_fraction'] = (value('client_cycles') + value('server_cycles')) / (elapsed * value('cpu_hz'))
    fields['cycle_scope'] = ('Protected step elapsed intervals include instrumentation, interrupt and preemption time; '
                             'exclude waits, benchmark and UART reporting. This fraction is not CPU utilization. '
                             'Lock acquisition intervals can overlap protected steps and are not added. '
                             'RPC tick spans measure coarse elapsed RTT; observed DWT cycles may stop during sleep and are not an independent wall-time clock. '
                             'RPC RTT includes inter-task/superloop scheduling and intentional response backpressure; '
                             'publish-call timing is local synchronous fanout, not remote consumer latency.')
    return fields

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--seconds', type=int, required=True)
    parser.add_argument('--cache-state', type=int, choices=range(4), help='Expected cache state from the independently recorded build profile')
    args = parser.parse_args()
    print(verify(args.log.read_text(), args.seconds, args.cache_state))

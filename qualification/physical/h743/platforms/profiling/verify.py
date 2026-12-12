#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate one finite profiling record; optional host START/STOP wall interval."""
import argparse
import json
import math
from pathlib import Path


def verify(text, host_seconds=None):
    records = [line for line in text.splitlines() if line.startswith('H743_CPU_PROFILE ')]
    if len(records) != 1:
        raise ValueError('expected exactly one profile record')
    fields = dict(item.split('=', 1) for item in records[0].split()[1:])
    method = fields.pop('method')
    n = {key: int(value) for key, value in fields.items()}
    if n['valid'] != 1 or not 0 < n['elapsed_us'] <= 60_000_000:
        raise ValueError('invalid or unbounded timer interval')
    if abs(n['elapsed_us'] - n['ticks'] * 1000) > 3000:
        raise ValueError('TIM2/SysTick interval mismatch')
    if (n['timer_psc'], n['timer_dier'], n['sleep_clock']) != (63, 0, 1):
        raise ValueError('unexpected TIM2 configuration')
    if (n['rcc_cr'] & 0x1D != 5 or n['rcc_cfgr'] & 0x803F != 0 or
        n['rcc_d1cfgr'] & 0xF0F != 0 or n['rcc_d2cfgr'] & 0x70 != 0 or
        n['timer_cr1'] & 0x379 != 1 or n['timer_smcr'] != 0 or
        n['timer_arr'] != 0xFFFFFFFF or n['timer_enabled'] != 1 or n['scb_scr'] & 4):
        raise ValueError('unexpected clock source, divider, or counter mode')
    if n['read_pairs'] != 32 or not 0 <= n['read_min_us'] <= n['read_max_us']:
        raise ValueError('invalid read overhead observation')
    methods = {
        'zephyr_native_idle_hook_permille': (0, 0),
        'threadx_native_idle_and_isr': (1, 1),
        'freertos_idle_task_residency_isr_charged_to_task': (1, 0),
        'baremetal_wfi_bracket_includes_wake_isr': (1, 0),
    }
    if method not in methods or (n['idle_us_available'], n['isr_us_available']) != methods[method]:
        raise ValueError('unknown method or incorrect availability')
    if not 0 <= n['idle_us'] <= n['elapsed_us'] or not 0 <= n['isr_us'] <= n['elapsed_us'] - n['idle_us']:
        raise ValueError('invalid accounting partition')
    if (not n['idle_us_available'] and n['idle_us'] != 0 or
        not n['isr_us_available'] and n['isr_us'] != 0):
        raise ValueError('unavailable fields must be zero')
    if n['idle_us_available']:
        expected = (n['elapsed_us'] - n['idle_us']) * 1_000_000 // n['elapsed_us']
        if n['native_load_permille'] != -1:
            raise ValueError('unexpected native per-mille measurement')
    else:
        if not 0 <= n['native_load_permille'] <= 1000:
            raise ValueError('invalid native load result')
        expected = n['native_load_permille'] * 1000
    if n['nonidle_ppm'] != expected:
        raise ValueError('nonidle arithmetic mismatch')
    if host_seconds is not None:
        # UART boundary serialization and host scheduling remain visible uncertainty.
        if not math.isfinite(host_seconds) or host_seconds <= 0 or abs(n['elapsed_us'] / 1e6 - host_seconds) > 0.25:
            raise ValueError('host wall interval differs by more than 250 ms')
    return {'method': method, **n, 'host_seconds': host_seconds,
            'hardware_qualified': False if host_seconds is None else 'requires full workload verifier'}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--host-seconds', type=float)
    args = parser.parse_args()
    print(json.dumps(verify(args.log.read_text(), args.host_seconds), indent=2))

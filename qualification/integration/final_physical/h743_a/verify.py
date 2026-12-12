#!/usr/bin/env python3
"""Independent terminal/counter/latency inventory verification; no board access."""
import argparse
import hashlib
import json
from pathlib import Path
import re


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--capture', type=Path, required=True)
    p.add_argument('--host', type=Path, required=True)
    p.add_argument('--minimum-seconds', type=float, default=0)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    host = json.loads((a.host / 'result.json').read_text())
    capture = json.loads((a.capture / 'manifest.json').read_text())
    build = json.loads((a.capture / 'build-manifest.json').read_text())
    assert host['status'] == 'passed'
    assert host['firmware_sha256'] == capture['firmware_sha256'] == build['firmware_sha256']
    assert hashlib.sha256((a.capture / 'firmware.elf').read_bytes()).hexdigest() == build['firmware_sha256']
    assert '** Verified OK **' in (a.capture / 'flash.log').read_text()
    records = [json.loads(line) for line in (a.capture / 'uart.jsonl').read_text().splitlines()]
    texts = [record['text'] for record in records if 'text' in record]
    boots = [i for i, line in enumerate(texts) if line.endswith('AETHER_NATIVE_USB_BOOT cache=3')]
    assert len(boots) == 1
    texts = texts[boots[0]:]
    assert not any('FAIL' in line or 'FAULT' in line for line in texts)
    assert texts.count('AETHER_NATIVE_USB_TERMINAL result=1') == 1
    dma = []
    checkpoints = []
    for line in texts:
        if line.startswith('AETHER_DMA requests='):
            value = {k:int(v) for k,v in re.findall(r'(\w+)=(\d+)', line)}
            n = value['requests']
            assert value == dict(requests=n, transfers=2*n, cancellations=n, reclaims=n, blocked=2*n, sentinels=1, free=2)
            assert not dma or n >= dma[-1]['requests']
            dma.append(value)
        if line.startswith('AETHER_USB_CHECKPOINT '):
            value = {k:int(v) for k,v in re.findall(r'(\w+)=(-?\d+)', line)}
            assert 0 <= value['cpu_permille'] <= 1000 and value['stack_rc'] == 0
            assert 0 <= value['stack_free'] <= 8192 and value['allocations'] == 0
            checkpoints.append(value)
    assert dma and dma[-1]['requests'] == host['device_counters'][0]
    assert host['device_counters'][1] == host['device_counters'][2]
    if a.minimum_seconds:
        assert host['elapsed_seconds'] >= a.minimum_seconds
        assert host['stop_monotonic'] - host['start_monotonic'] == host['elapsed_seconds']
        assert host['requests'] == host['responses'] == host['device_counters'][0]
        assert (a.host / 'latency-u64le-ns.bin').stat().st_size == 8 * host['requests']
        assert checkpoints
    result = dict(status='PASS', fixture_revision=build['fixture_revision'], firmware_sha256=build['firmware_sha256'],
                  dma_terminal=dma[-1], firmware_checkpoints=len(checkpoints),
                  elapsed_seconds=host.get('elapsed_seconds'),
                  minimum_stack_free=min((x['stack_free'] for x in checkpoints), default=None),
                  cpu_permille_observations=[x['cpu_permille'] for x in checkpoints],
                  discarded_preboot_lines=boots[0], recovery=host.get('recovery', []),
                  scope='real native USB and DMA; soft-disconnect recovery; firmware serialized polling workload')
    a.output.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))

if __name__ == '__main__':
    main()

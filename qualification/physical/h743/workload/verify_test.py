#!/usr/bin/env python3
"""Exercise real runner output and reject changed accounting/benchmark coverage."""
import re
import subprocess
import sys
from verify import verify
text = subprocess.check_output([sys.argv[1]], text=True)
verify(text, 10)
for modified in (text.replace('response_retries=', 'missing_retries='),
                 text.replace('H743_START ', 'IGNORED_START '),
                 text.replace('H743_STOP ', 'IGNORED_STOP '),
                 text.replace('H743_SAMPLE index=0 ', 'IGNORED index=0 '),
                 text + '\nH743_FORMAT_FAILURE\n',
                 text + '\nAETHER H743 TERMINAL FAIL\n',
                 text.replace('expected_cache_state=0', 'expected_cache_state=3'),
                 re.sub(r'cpu_tick_samples=\d+', 'cpu_tick_samples=0', text),
                 re.sub(r'cpu_idle_tick_samples=\d+', 'cpu_idle_tick_samples=4294967295', text),
                 re.sub(r'cpu_nonidle_ppm=\d+', 'cpu_nonidle_ppm=999999', text),
                 text.replace('H743_RPC_SAMPLE index=0 ', 'IGNORED index=0 '),
                 text.replace('H743_FANOUT_SAMPLE index=0 ', 'IGNORED index=0 '),
                 text.replace('rpc_count=', 'missing_rpc_count='),
                 re.sub(r'rpc_max_ticks=\d+', 'rpc_max_ticks=100000000', text),
                 text.replace('delivered=2 rejected=0', 'delivered=1 rejected=0')):
    try:
        verify(modified, 10)
    except (ValueError, KeyError):
        pass
    else:
        raise AssertionError('invalid terminal accepted')
print('host runner formatting/accounting and negative verification passed')

try:
    verify(text, 10, 3)
except ValueError:
    pass
else:
    raise AssertionError('wrong cache build profile accepted')

# Bound actual emitted field inventory at maximum decimal widths, including
# 128 bytes of combined build identifiers. Never run an eight-hour host loop.
terminal = next(row for row in text.splitlines() if row.startswith('H743_TERMINAL '))
worst = []
for word in terminal.split():
    if '=' not in word:
        worst.append(word)
        continue
    key, number = word.split('=', 1)
    worst.append(key + '=' + ('x' * 64 if key in ('platform', 'revision') else '18446744073709551615'))
assert len(' '.join(worst)) + 2 <= 2048, 'terminal worst-case format capacity'

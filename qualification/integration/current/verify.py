#!/usr/bin/env python3
"""Verify finite combined native execution; deterministic hooks are not hardware timing."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[3]
out = Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
result = subprocess.run([sys.argv[1]], text=True, capture_output=True, timeout=30)
(out / 'uart.bin').write_text(result.stdout)
(out / 'stderr.log').write_text(result.stderr)
assert result.returncode == 0

def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    loaded = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(loaded)
    return loaded

base = module('terminal', root / 'qualification/physical/h743/workload/verify.py')
combined = module('combined', root / 'qualification/integration/final_physical/h743_b/verify_combined.py')
terminal = base.verify(result.stdout, 10)
counts = combined.verify(out)
report = dict(passed=True, scope='Finite native process using deterministic clock/platform hooks; no MCU or physical timing claim', terminal=terminal, combined=counts)
(out / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(dict(passed=True, submitted=terminal['submitted'], rounds=terminal['rounds'])))

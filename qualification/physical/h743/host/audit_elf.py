#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Retain linked footprint/symbol inventory; not runtime allocation proof."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('firmware', type=Path)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=False)
toolchain = Path('/nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1/bin')
outputs = {}
for tool, flags in [('nm', ['-S', '-C']), ('size', ['-A']), ('objdump', ['-h'])]:
    outputs[tool] = subprocess.check_output([str(toolchain / ('arm-none-eabi-' + tool)), *flags, str(args.firmware)], text=True)
    (args.output / (tool + '.txt')).write_text(outputs[tool])
review = [line for line in outputs['nm'].splitlines() if re.search(r'\b(malloc|calloc|realloc|free|aligned_alloc|posix_memalign|_sbrk|pvPortMalloc|vPortFree|__cxa_throw|__cxa_allocate_exception|__atomic_\w+)\b|operator new\(', line)]
report = {'firmware_sha256': hashlib.sha256(args.firmware.read_bytes()).hexdigest(),
          'allocation_exception_atomic_symbols_for_review': review,
          'scope': 'Linked inventory. Absence does not rule out custom/inlined allocation; stack reservations and watermark require separate evidence.'}
(args.output / 'audit.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report))

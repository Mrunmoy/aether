#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Reject linked heap, printf, C++ exception/unwind and out-of-line atomic helpers."""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path


def forbidden(symbol):
    # Wrappers are fixture failure guards, not allocator implementations.
    if symbol.startswith('__wrap_'):
        return False
    return bool(re.fullmatch(r'_?(malloc|calloc|realloc|free|aligned_alloc|memalign|valloc|pvalloc|sbrk)(_r)?', symbol)
                or re.match(r'_Z(nw|na|dl|da)', symbol)
                or re.match(r'_ZSt.*(__throw|terminate|unexpected)', symbol)
                or re.match(r'(__cxa_(throw|rethrow|allocate_exception|free_exception|begin_catch|end_catch)|__gxx_personality|_Unwind_|__aeabi_unwind_|__atomic_|__sync_)', symbol)
                or re.search(r'(^|_)(v?snprintf|v?sprintf|v?printf|v?fprintf|v?asprintf)(_r)?$', symbol))


def audit(nm, elf):
    output = subprocess.check_output([nm, '-a', str(elf)], text=True)
    symbols = [line.split()[-1] for line in output.splitlines() if line.split()]
    bad = sorted(set(symbol for symbol in symbols if forbidden(symbol)))
    return {'elf': str(elf), 'sha256': hashlib.sha256(elf.read_bytes()).hexdigest(),
            'forbidden_symbols': bad, 'result': 'FAIL' if bad else 'PASS',
            'allocation_guards': sorted(set(s for s in symbols if s.startswith('__wrap_')))}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nm', required=True)
    parser.add_argument('elf', nargs='+', type=Path)
    args = parser.parse_args()
    results = [audit(args.nm, elf) for elf in args.elf]
    print(json.dumps(results, indent=2))
    raise SystemExit(any(r['result'] != 'PASS' for r in results))

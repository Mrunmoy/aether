#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Collect only qualified ARM SDKs and their summary into release assets."""
import hashlib
import json
from pathlib import Path
import shutil
import sys

native, arm = map(Path, sys.argv[1:])
p = json.loads((native / 'provenance.json').read_text())
a = json.loads((arm / 'qualification.json').read_text())
assert a['source_revision'] == p['commit']
assert set(a['targets']) == {'m0', 'm0plus', 'm4', 'm7', 'a9'}
for profile, data in a['targets'].items():
    original = arm / data['archive']
    assert hashlib.sha256(original.read_bytes()).hexdigest() == data['archive_sha256']
    name = f"aether-arm-{profile}-sdk-{p['version']}-{p['commit'][:12]}.tar.gz"
    shutil.copyfile(original, native / name)
    data['archive'] = name
(native / 'arm-qualification.json').write_text(json.dumps(a, indent=2) + '\n')
(native / 'SHA256SUMS').write_text(''.join(
    f'{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.name}\n'
    for f in sorted(native.iterdir()) if f.name != 'SHA256SUMS'))

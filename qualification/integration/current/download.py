#!/usr/bin/env python3
"""Download corrected public packages and verify exact tags and publisher checksums."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

PACKAGES = {
    'aeolus': ('Mrunmoy/aeolus', 'v0.1.2', '7adec432c7e9e96f43be9fea9098eeab90052733', 'SHA256SUMS.txt'),
    'ouroboros': ('Mrunmoy/Ouroboros', 'v2.0.1', '81c6dd10a06597a31e3edcbabf0115f271596c86', 'ouroboros-v2.0.1.tar.gz.sha256'),
}
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--output', type=Path, required=True)
a = p.parse_args(); a.output.mkdir(parents=True, exist_ok=False)
results = {}
for name, (repo, tag, revision, checksum) in PACKAGES.items():
    release = json.loads(subprocess.check_output(['gh', 'api', f'repos/{repo}/releases/tags/{tag}']))
    ref = json.loads(subprocess.check_output(['gh', 'api', f'repos/{repo}/git/ref/tags/{tag}']))
    if ref['object']['type'] == 'tag':
        ref = json.loads(subprocess.check_output(['gh', 'api', ref['object']['url']]))
    assert ref['object']['sha'] == revision
    subprocess.run(['gh', 'release', 'download', tag, '--repo', repo, '--dir', str(a.output)], check=True)
    checks = {}
    for line in (a.output / checksum).read_text().splitlines():
        expected, file = line.split(maxsplit=1)
        file = Path(file.lstrip('*')).name
        actual = hashlib.sha256((a.output / file).read_bytes()).hexdigest()
        assert actual == expected, file
        checks[file] = actual
    results[name] = dict(repository=repo, version=tag, revision=revision, release_url=release['html_url'], checksums=checks)
(a.output / 'dependencies.json').write_text(json.dumps(results, indent=2) + '\n')
print(json.dumps(results, indent=2))

#!/usr/bin/env python3
"""Verify a retained archive and every regular member without extracting files."""
import argparse
import hashlib
import json
from pathlib import Path
import tarfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('--prefix', required=True)
    args = parser.parse_args()
    inventory = json.loads(args.inventory.read_text())
    archive = args.inventory.parent / inventory['archive']
    assert hashlib.sha256(archive.read_bytes()).hexdigest() == inventory['sha256']
    expected = {args.prefix + '/' + row['path']: row for row in inventory['entries']}
    assert len(expected) == len(inventory['entries'])
    seen = set()
    with tarfile.open(archive) as source:
        for member in source:
            assert member.isfile() and member.name in expected and member.name not in seen
            seen.add(member.name)
            row = expected[member.name]
            digest = hashlib.sha256()
            count = 0
            with source.extractfile(member) as data:
                while chunk := data.read(1024 * 1024):
                    digest.update(chunk)
                    count += len(chunk)
            assert count == row['bytes'] and digest.hexdigest() == row['sha256']
    assert seen == set(expected)
    print(json.dumps(dict(passed=True, archive=str(archive), files=len(seen))))


if __name__ == '__main__':
    main()

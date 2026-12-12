#!/usr/bin/env python3
"""Build isolated combined H743 qualification from exact published source packages."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile

BASE = Path(__file__).resolve().parent
BASELINE = '5d088f0'
PACKAGES = {
    'aether': ('0.1.0', '9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16', 'b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2'),
    'aeolus': ('0.1.1', '4c814b9c87195cea27483d6d28d1f1d6dbcb6892', 'e83444cc87466b129838ffc3f8e72433de365602393ef7a977754118e254f77c'),
    'ouroboros': ('2.0.0', 'a5898f9649e13f479b29794aad7531c5f0e270c9', 'df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073'),
}
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def extract(archive, destination):
    destination.mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive) as source:
        source.extractall(destination, filter='data')
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in PACKAGES: parser.add_argument('--'+name, type=Path, required=True)
    parser.add_argument('--repository', type=Path, default=BASE.parents[3])
    parser.add_argument('--platform', choices=['baremetal','freertos','threadx','zephyr'], required=True)
    parser.add_argument('--seconds', type=int, default=10)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--cache', action='store_true')
    parser.add_argument('--cpu-profile', action='store_true')
    args=parser.parse_args()
    for name,(_,_,expected) in PACKAGES.items():
        if digest(getattr(args,name))!=expected: parser.error(name+' published archive checksum mismatch')
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    inputs=out/'inputs';inputs.mkdir()
    for name in PACKAGES: shutil.copy2(getattr(args,name),inputs/(name+'.tar.gz'))
    source=out/'source';extract(inputs/'aether.tar.gz',source)
    subprocess.run(['git','-C',str(args.repository),'archive','--output='+str(inputs/'baseline.tar'),BASELINE,'qualification/physical/h743'],check=True)
    extract(inputs/'baseline.tar',source)
    fixture=source/'qualification/physical/h743'
    shutil.copytree(BASE/'overlay',fixture,dirs_exist_ok=True)
    extract(inputs/'aeolus.tar.gz',out/'aeolus')
    extract(inputs/'ouroboros.tar.gz',out/'ouroboros')
    inventory={str(p.relative_to(BASE)):digest(p) for p in sorted(BASE.rglob('*')) if p.is_file() and '__pycache__' not in p.parts and 'evidence' not in p.parts}
    identity={'baseline':BASELINE,'packages':PACKAGES,'fixture':inventory}
    revision=hashlib.sha256(json.dumps(identity,sort_keys=True).encode()).hexdigest()
    (out/'identity.json').write_text(json.dumps(identity,indent=2)+'\n')
    env=os.environ.copy();env.update(AETHER_COMBINED_REVISION=revision,COMBINED_AEOLUS_SOURCE=str(out/'aeolus/aeolus-0.1.1'),COMBINED_OUROBOROS_INCLUDE=str(out/'ouroboros/include'))
    command=['python3',str(fixture/'platforms/build.py'),'--revision',revision,'--platform',args.platform,'--seconds',str(args.seconds),'--out',str(out/'build')]
    if args.cache:command.append('--cache')
    if args.cpu_profile:command.append('--cpu-profile')
    (out/'command.json').write_text(json.dumps(command,indent=2)+'\n')
    subprocess.run(command,env=env,check=True)
    manifest=json.loads((out/'build/manifest.json').read_text());manifest.update(source_packages=PACKAGES,fixture_inventory_sha256=digest(out/'identity.json'),fixture_identity=revision,baseline_fixture_commit=BASELINE)
    (out/'build/manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'fixture_identity':revision,'manifest':str(out/'build/manifest.json'),'firmware':manifest['binary']},indent=2))
if __name__=='__main__':main()

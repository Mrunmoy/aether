#!/usr/bin/env python3
"""Automated SSH deployment of pinned published packages; no dependency edits."""
import argparse,hashlib,shlex,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--host',required=True);p.add_argument('--aether',type=Path,required=True);p.add_argument('--aeolus',type=Path,required=True);p.add_argument('--ouroboros',type=Path,required=True);p.add_argument('--remote-root',default='/tmp/aether-final-physical');a=p.parse_args()
root=Path(__file__).parent
packages=[(a.aether,'aether-source-v0.1.0-9f37b5f2a7fd.tar.gz','b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2'),(a.aeolus,'aeolus-0.1.1-src.tar.gz','e83444cc87466b129838ffc3f8e72433de365602393ef7a977754118e254f77c'),(a.ouroboros,'ouroboros-v2.0.0.tar.gz','df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073')]
for path,name,digest in packages:assert path.name==name and hashlib.sha256(path.read_bytes()).hexdigest()==digest
remote=shlex.quote(a.remote_root)
subprocess.run(['ssh','-o','BatchMode=yes',a.host,f'mkdir -p {remote}/assets'],check=True)
with tempfile.TemporaryDirectory() as temp:
 sums=Path(temp)/'EXPECTED_SHA256SUMS';sums.write_text(''.join(f'{digest}  assets/{name}\n' for _,name,digest in packages))
 subprocess.run(['scp',*[str(x[0]) for x in packages],str(sums),f'{a.host}:{a.remote_root}/assets/'],check=True)
subprocess.run(['scp','-r',str(root/'fixture'),str(root/'generated'),str(root/'prepare.sh'),f'{a.host}:{a.remote_root}/'],check=True)
subprocess.run(['ssh','-o','BatchMode=yes',a.host,f'bash {remote}/prepare.sh {remote}'],check=True)

#!/usr/bin/env python3
"""Cross-link corrected exported packages on five ARM profiles; never accesses hardware."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--arm-packages',type=Path,required=True)
p.add_argument('--aeolus-source',type=Path,required=True)
p.add_argument('--ouroboros-prefix',type=Path,required=True)
p.add_argument('--output',type=Path,required=True)
a=p.parse_args();a.output.mkdir(parents=True,exist_ok=False)
root=Path(__file__).resolve().parent
records=[]
def run(args,log):
    proc=subprocess.run(list(map(str,args)),capture_output=True,text=True,timeout=300)
    with log.open('a') as f:f.write('$ '+' '.join(map(str,args))+'\n'+proc.stdout+proc.stderr)
    assert proc.returncode==0, str(log)
    return proc.stdout+proc.stderr
for profile in ['m0','m0plus','m4','m7','a9']:
    out=a.output/profile;out.mkdir();log=out/'commands.log'
    aether=(a.arm_packages/profile/'extracted').resolve();toolchain=aether/'share/aether-arm/toolchain.cmake'
    prefix=(out/'aeolus-install').resolve()
    run(['cmake','-S',a.aeolus_source,'-B',out/'aeolus-build','-DCMAKE_BUILD_TYPE=MinSizeRel','-DCMAKE_TOOLCHAIN_FILE='+str(toolchain),'-DCMAKE_INSTALL_PREFIX='+str(prefix),'-DCMAKE_INSTALL_LIBDIR=lib','-DAEOLUS_BUILD_TESTS=OFF','-DAEOLUS_BUILD_EXAMPLES=OFF','-DAEOLUS_BUILD_HOSTED=OFF'],log)
    run(['cmake','--build',out/'aeolus-build','--parallel','2'],log)
    run(['cmake','--install',out/'aeolus-build'],log)
    run(['cmake','-S',root/'embedded','-B',out/'consumer','-DCMAKE_BUILD_TYPE=MinSizeRel','-DCMAKE_TOOLCHAIN_FILE='+str(toolchain),'-DCMAKE_PREFIX_PATH='+';'.join(map(str,[aether,prefix,a.ouroboros_prefix.resolve()])),'-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF','-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF'],log)
    run(['cmake','--build',out/'consumer','--parallel','2'],log)
    image=out/'consumer/sdk_consumer';assert not run(['arm-none-eabi-nm','-u',image],log).strip()
    status='cross-linked, no physical execution'
    if profile=='m0':
        text=run(['qemu-system-arm','-M','microbit','-nographic','-semihosting-config','enable=on,target=native','-kernel',image],log)
        assert 'AETHER INSTALLED ARM CPP SDK PASS' in text
        status='QEMU executed; not physical hardware'
    records.append(dict(profile=profile,status=status,sha256=hashlib.sha256(image.read_bytes()).hexdigest()))
    (a.output/'result.json').write_text(json.dumps(records,indent=2)+'\n')
    print(profile,status,flush=True)

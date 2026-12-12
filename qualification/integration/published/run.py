#!/usr/bin/env python3
"""Finite host qualification using only independently extracted release assets."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import signal
import subprocess
import tarfile
import time

HERE = Path(__file__).resolve().parent
ASSETS = {
    'aether': ('aether-linux-ipc-sdk-v0.1.0-9f37b5f2a7fd-linux-x86_64.tar.gz', '1c9b9c7b93bb4c2069051161af8e5e41ca99b3210e3762cd3979133c843cf99c'),
    'aeolus': ('aeolus-0.1.0-linux-x86_64.tar.gz', '59640aa3cfc7a39d92b29f1df664657b83b6258bf258f722ab8c6215f0e9a222'),
    'ouroboros': ('ouroboros-1.0.0.tar.gz', '8ec8608a196176f7de6bd8b3f710fe0b65d15f5b2d0ac8883ebe3b4deec0db13'),
}
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def save(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True)+'\n')
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assets',type=Path,required=True,help='Directory with aether/, aeolus/, ouroboros/ published downloads')
    parser.add_argument('--output',type=Path,required=True,help='New private output directory')
    parser.add_argument('--repetitions',type=int,default=3)
    args=parser.parse_args()
    assert 1 <= args.repetitions <= 3
    out=args.output.resolve();out.mkdir(mode=0o700)
    commands=[]
    def run(command, log, timeout=30):
        command=list(map(str,command));commands.append(command);save(out/'commands.json',commands)
        with (out/log).open('wb') as stream:
            process=subprocess.Popen(command,stdout=stream,stderr=subprocess.STDOUT,start_new_session=True)
            try: code=process.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid,signal.SIGKILL);process.wait();raise
        assert code==0, f'{log}: exit {code}'
        return (out/log).read_text()
    manifests={};prefix={}
    for name,(filename,expected) in ASSETS.items():
        archive=args.assets/name/filename
        assert digest(archive)==expected,(name,'asset checksum mismatch')
        dest=out/'installed'/name;dest.mkdir(parents=True)
        with tarfile.open(archive) as tar:
            for member in tar.getmembers():
                parts=Path(member.name).parts
                assert not Path(member.name).is_absolute() and '..' not in parts
            tar.extractall(dest,filter='data')
        prefix[name]=dest if name=='aether' else dest/('aeolus-0.1.0-linux-x86_64' if name=='aeolus' else 'ouroboros-1.0.0')
        manifests[name]={'file':filename,'sha256':expected}
    for name,checksumfile in [('aether','SHA256SUMS'),('aeolus','SHA256SUMS.txt')]:
        checks={line.split()[1]:line.split()[0] for line in (args.assets/name/checksumfile).read_text().splitlines()}
        assert checks[ASSETS[name][0]]==ASSETS[name][1]
    assert (prefix['aeolus']/'BUILD_COMMIT').read_text().strip()=='212694b61a9f4e907b4080623481369169eb6dd3'
    sdk=json.loads((prefix['aether']/'AETHER_SDK.json').read_text())
    assert '9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16' in json.dumps(sdk)
    tag=json.loads((HERE/'discovery/ouroboros-spsc-tag-content.json').read_text())
    assert base64.b64decode(tag['content'])==(prefix['ouroboros']/'include/spsc/RingBuffer.h').read_bytes()
    manifests['ouroboros'].update(tag_commit='df296508079fc47de9775cf9f027ac03c9cdbae9',spsc_header_matches_tag=True,publisher_checksum=False)
    source=out/'source';source.mkdir()
    source_hashes={}
    for name in ('CMakeLists.txt','daq.cpp','rpc.cpp','run.py','README.md'):
        shutil.copy2(HERE/name,source/name);source_hashes[name]=digest(source/name)
    shutil.copytree(HERE/'discovery',source/'discovery')
    with tarfile.open(out/'fixture-source.tar.gz','w:gz') as tar:tar.add(source,arcname='source')
    revision=subprocess.check_output(['git','rev-parse','HEAD'],cwd=HERE,text=True).strip()
    dirty=subprocess.check_output(['git','status','--porcelain','--',str(HERE)],cwd=HERE,text=True)
    assert not dirty, 'Commit the scoped fixture before exact-source qualification'
    environment={'platform':platform.platform(),'machine':platform.machine(),'affinity':sorted(os.sched_getaffinity(0)),
                 'nice':os.getpriority(os.PRIO_PROCESS,0),'load':os.getloadavg(),'cpuinfo':Path('/proc/cpuinfo').read_text(),
                 'meminfo':Path('/proc/meminfo').read_text(),'started_utc':time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime())}
    save(out/'environment.json',environment)
    manifest={'fixture_revision':revision,'fixture_status':dirty,'source_sha256':source_hashes,'packages':manifests,
              'repetitions':args.repetitions,'primary_untraced_assertion':True,'standalone_release_modified':False,
              'note':'Published header-only Ouroboros is consumed directly; no source-tree fallback, no dependency modifications.'}
    save(out/'manifest.json',manifest)
    build=out/'build'
    run(['cmake','-S',source,'-B',build,'-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_PREFIX_PATH='+str(prefix['aether'])+';'+str(prefix['aeolus']),
         '-DOUROBOROS_PREFIX='+str(prefix['ouroboros']),'-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF',
         '-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF','-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'],'configure.log')
    run(['cmake','--build',build,'-j2','--verbose'],'build.log',60)
    cache=(build/'CMakeCache.txt').read_text()
    resolved={}
    for line in cache.splitlines():
        if '_DIR:PATH=' in line and (line.startswith('aether') or line.startswith('aeolus')):
            key,value=line.split('=',1);assert Path(value).is_relative_to(out/'installed');resolved[key]=value
    assert any(k.startswith('aether_linux_ipc') for k in resolved) and any(k.startswith('aeolus') for k in resolved)
    manifest['cmake_packages']=resolved;manifest['binaries']={name:digest(build/name) for name in ('rpc','daq')}
    save(out/'manifest.json',manifest)
    run(['c++','--version'],'compiler.log')
    results=[]
    modes=[('native','aether'),('aeolus','aether'),('native','ouroboros'),('aeolus','ouroboros')]
    for repetition in range(args.repetitions):
        for scheduler,queue in modes[repetition:]+modes[:repetition]:
            label=f'daq-{repetition+1}-{scheduler}-{queue}'
            text=run([build/'daq',scheduler,queue],label+'.log',20)
            rows=[json.loads(line) for line in text.splitlines() if line.startswith('{')]
            process_rows=[r for r in rows if r['kind']=='daq'];assert len(process_rows)==6
            by_role={r['role']:r for r in process_rows};assert set(by_role)==set(range(6))
            assert all(r['threads']==1 and r['resources_final']==0 and r['leases_final']==0 and r['max_dispatch']<=4 for r in process_rows)
            assert by_role[0]['consumed']==by_role[0]['reclaims']==240
            assert by_role[0]['rpc_executed']==by_role[0]['rpc_sent']==16 and by_role[0]['rpc_response_full']>0
            assert by_role[1]['produced']==240 and by_role[1]['rpc_submitted']==by_role[1]['rpc_collected']==16
            subs=[r for r in rows if r['kind']=='subscriber'];assert len(subs)==4
            assert by_role[0]['released']==sum(r['accepted'] for r in subs)
            for r in subs:
                assert r['accepted']+r['rejected']==240
                assert (r['rejected']>0) if r['index']==1 else (r['accepted']==240)
                assert by_role[r['index']+2]['consumed']==r['accepted']
            for row in rows:row.update(case=label,repetition=repetition+1)
            results+=rows;save(out/'results.json',results);print('PASS',label,flush=True)
        for mode in (('standalone','aeolus') if repetition%2==0 else ('aeolus','standalone')):
            label=f'rpc-{repetition+1}-{mode}'
            text=run([build/'rpc',mode],label+'.log',20)
            rows=[json.loads(line) for line in text.splitlines() if line.startswith('{')];assert len(rows)==2
            client=next(r for r in rows if r['role']=='client');server=next(r for r in rows if r['role']=='server')
            assert client['submitted']==client['collected']==128 and client['responded']==112
            assert client['cancelled']==client['timed_out']==client['late']==8
            assert server['received']==128 and server['server_sent']==120 and server['response_full']>0
            assert client['idle_timer_callbacks']==1 and client['idle_source_callbacks']==0 and client['idle_wait_cycles']==1
            assert all(r['threads']==1 and r['max_wakes_per_progress']<=1 and r['aeolus_work_accepted']==0 for r in rows)
            for row in rows:row.update(kind='rpc',case=label,repetition=repetition+1)
            results+=rows;save(out/'results.json',results);print('PASS',label,flush=True)
    manifest['passed']=True;manifest['finished_utc']=time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime());save(out/'manifest.json',manifest)
    (out/'SHA256SUMS').write_text(''.join(digest(p)+'  '+p.name+'\n' for p in sorted(out.iterdir()) if p.is_file() and p.name!='SHA256SUMS'))
    print('PASS: published ecosystem package qualification',flush=True)
if __name__=='__main__': main()

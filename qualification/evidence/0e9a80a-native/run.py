import subprocess,os,pathlib,json,time,sys,hashlib
base=pathlib.Path(__file__).resolve().parent
source=base/'source'
def run(name,args,env=None):
    start=time.time(); merged=dict(os.environ,AETHER_JOBS='2');merged.update(env or {})
    with (base/(name+'.log')).open('w') as log:
        log.write('COMMAND '+json.dumps(args)+'\nENV '+json.dumps(env or {})+'\n');log.flush()
        p=subprocess.run(args,cwd=source,env=merged,stdout=log,stderr=subprocess.STDOUT)
    record={'name':name,'args':args,'env':env or {},'returncode':p.returncode,'seconds':time.time()-start}
    with (base/'results.jsonl').open('a') as f:f.write(json.dumps(record)+'\n')
    print(json.dumps(record),flush=True)
    return p.returncode
if __name__=='__main__':
    stage=sys.argv[1]
    if stage=='gcc':
        sys.exit(run('gcc-full',['python3','build.py','-t','--build-dir',str(base/'gcc')]))
    if stage=='asan':
        sys.exit(run('gcc-asan-full',['python3','build.py','-t','--sanitizers','address,undefined','--build-dir',str(base/'asan')],{'ASAN_OPTIONS':'detect_leaks=1:halt_on_error=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1'}))

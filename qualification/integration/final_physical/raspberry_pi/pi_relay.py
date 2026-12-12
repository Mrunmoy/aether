import argparse,os,select,subprocess,time,json,re
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--client',required=True);p.add_argument('--server',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();a.output.mkdir(exist_ok=False)
cf=open(a.output/'client.json','wb');sf=open(a.output/'server.log','wb')
def start(host,command,err):return subprocess.Popen(['ssh','-T','-o','BatchMode=yes','-o','ConnectTimeout=10',host,command],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=err)
c=start(a.client,'python3 /tmp/aether-final-physical/pi-client/pi_client.py',cf);s=start(a.server,'/tmp/aether-final-physical/build/distributed/distributed_service',sf)
for proc in(c,s):os.set_blocking(proc.stdin.fileno(),False);os.set_blocking(proc.stdout.fileno(),False)
buffers={c:bytearray(),s:bytearray()};counts={c:0,s:0};start_ns=time.monotonic_ns()
try:
 while c.poll() is None:
  assert time.monotonic_ns()-start_ns<30_000_000_000
  ready,_,_=select.select([c.stdout,s.stdout],[],[],.01)
  for source,dest in((c,s),(s,c)):
   if source.stdout in ready:
    data=os.read(source.stdout.fileno(),4096)
    if data:buffers[dest].extend(data)
   if buffers[dest]:
    try:n=os.write(dest.stdin.fileno(),buffers[dest]);del buffers[dest][:n];counts[dest]+=n
    except BlockingIOError:pass
 assert c.wait()==0 and not buffers[s] and not buffers[c]
 s.stdin.close();assert s.wait(timeout=10)==0
 cf.close();sf.close();result=json.loads((a.output/'client.json').read_text());assert result['passed'] and result['sent']==counts[s] and result['received']==counts[c]
 server=(a.output/'server.log').read_text();assert 'calls=32 notifications=8' in server and 'pipeline_published=32 reclaimed=32 reservation_cancelled=32 full=32 dispatched=32' in server
 result.update(client=a.client,server=a.server,topology='Pi client -> SSH stdio -> Ubuntu relay -> SSH stdio -> Pi server',elapsed_ns=time.monotonic_ns()-start_ns)
 (a.output/'relay.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))
finally:
 for proc in(c,s):
  if proc.poll() is None:proc.kill();proc.wait()
 cf.close();sf.close()

#!/usr/bin/env python3
"""Physical Pi integration via an application-provided SSH stdio byte carrier."""
import argparse, hashlib, importlib.util, json, os, resource, select, subprocess, sys, time
from pathlib import Path
p=argparse.ArgumentParser(); p.add_argument('--host',required=True); p.add_argument('--seconds',type=float,default=10); p.add_argument('--root',type=Path,default=Path(__file__).parent); p.add_argument('--output',type=Path,required=True); a=p.parse_args()
assert 0<a.seconds<=30000
sys.path.insert(0,str(a.root/'published'))
from tools.aether_stream.stream import StreamClient,Backpressure
spec=importlib.util.spec_from_file_location('echo_core',a.root/'generated/echo_core.py'); api=importlib.util.module_from_spec(spec); sys.modules[spec.name]=api; spec.loader.exec_module(api)
a.output.mkdir(parents=True,exist_ok=False)
identity=subprocess.run(['ssh','-T','-o','BatchMode=yes','-o','ConnectTimeout=10',a.host,'uname -a; getconf LONG_BIT; cat /proc/device-tree/model; printf "\\n"; cat /etc/os-release; sha256sum /tmp/aether-final-physical/build/distributed/distributed_service /tmp/aether-final-physical/assets/*.tar.gz'],check=True,capture_output=True,text=True).stdout
manifest=dict(remote_identity_and_hashes=identity,versions={'aether':'0.1.0','aeolus':'0.1.1','ouroboros':'2.0.0'},aether_revision='9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16',aeolus_revision='4c814b9c87195cea27483d6d28d1f1d6dbcb6892',ouroboros_release_target='a5898f9649e13f479b29794aad7531c5f0e270c9',requested_seconds=a.seconds,scope='Ubuntu to physical Pi via SSH stdio; synchronous generated service dispatches one bounded Aeolus source using Ouroboros capacity-one reservations; not native networking, DMA, or ISR qualification',hashes={str(path):hashlib.sha256(path.read_bytes()).hexdigest() for path in [Path(__file__),a.root/'generated/echo_core.py',*sorted((a.root/'fixture').glob('*'))] if path.is_file()})
(a.output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
err=open(a.output/'remote-stderr.log','wb')
proc=subprocess.Popen(['ssh','-T','-o','BatchMode=yes','-o','ConnectTimeout=10',a.host,'/tmp/aether-final-physical/build/distributed/distributed_service'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=err)
os.set_blocking(proc.stdout.fileno(),False); os.set_blocking(proc.stdin.fileno(),False)
class IO:
 def read(self,n): return os.read(proc.stdout.fileno(),min(n,7))
 def write(self,b): return os.write(proc.stdin.fileno(),b[:5])
driver=StreamClient(api.Client(77,capacity=2),IO())
counts=dict(submitted=0,completed=0,cancelled=0,expired=0,late=0,notifications=0,backpressure=0,read_bytes=0,written_bytes=0)
latency=[0]*32
started=time.monotonic_ns(); last_checkpoint=started; before=resource.getrusage(resource.RUSAGE_SELF)
def save(final=False):
 now=time.monotonic_ns(); usage=resource.getrusage(resource.RUSAGE_SELF)
 value=dict(host=a.host,carrier='SSH stdio (application transport)',elapsed_ns=now-started,counts=counts,latency_log2_us_buckets=latency,host_user_cpu_s=usage.ru_utime-before.ru_utime,host_system_cpu_s=usage.ru_stime-before.ru_stime,host_maxrss_kib=usage.ru_maxrss,host_current_status=Path('/proc/self/status').read_text().split('VmRSS:')[1].splitlines()[0].strip(),passed=final)
 with open(a.output/'checkpoints.jsonl','a') as f: f.write(json.dumps(value,sort_keys=True)+'\n')
 print(json.dumps(value,sort_keys=True),flush=True)
def step(readable=True):
 current=time.monotonic_ns(); driver.advance(current)
 r,w,_=select.select([proc.stdout] if readable else [],[proc.stdin] if driver.tx_pending else [],[],0.01)
 result=driver.step(tick=time.monotonic_ns(),readable=bool(r),writable=bool(w),call_budget=64,frame_budget=8)
 assert result.state=='active',result
 counts['read_bytes']+=result.read;counts['written_bytes']+=result.written
 for rejection in result.rejected:
  assert rejection=='unknown, duplicate, late or wrong-contract response',rejection
  counts['late']+=1
 return result.events
def until(predicate,events=None,readable=True):
 deadline=time.monotonic_ns()+5_000_000_000
 while not predicate():
  assert time.monotonic_ns()<deadline,'bounded progress timeout'
  seen=step(readable)
  if events is not None: events.extend(seen)
try:
 events=[];driver.negotiate(time.monotonic_ns()+5_000_000_000);until(lambda:'negotiated' in events,events)
 while time.monotonic_ns()-started<int(a.seconds*1e9):
  i=counts['submitted']; payload=[(i+j)&255 for j in range(8)]; t0=time.monotonic_ns(); mode=i%32
  deadline=t0+5_000_000_000 if mode!=2 else t0+1_000_000
  ticket=driver.submit('copy',{'data':payload},deadline);counts['submitted']+=1
  try: driver.submit('copy',{'data':[]},deadline)
  except Backpressure: counts['backpressure']+=1
  else: raise AssertionError('single TX bound not enforced')
  until(lambda:not driver.tx_pending,readable=False)
  if mode in (1,2):
   target=counts['late']+1
   if mode==1: driver.client.cancel(ticket);counts['cancelled']+=1
   else:
    while time.monotonic_ns()<deadline: time.sleep(0.0001)
    driver.advance(time.monotonic_ns());counts['expired']+=1
   expected='cancelled' if mode==1 else 'timed_out';assert driver.client.collect(ticket).state==expected
   until(lambda:counts['late']==target)
  else:
   until(lambda:driver.client.poll(ticket).state=='completed')
   result=driver.client.collect(ticket); assert result.remote_status==7 and result.value=={'result':payload};counts['completed']+=1
   us=max(1,(time.monotonic_ns()-t0)//1000);latency[min(31,us.bit_length()-1)]+=1
  if i%16==0:
   events=[];driver.notify('note',{'value':i});until(lambda:('note',{'value':i}) in events,events);counts['notifications']+=1
  now=time.monotonic_ns()
  if now-last_checkpoint>=10_000_000_000: save();last_checkpoint=now
 assert counts['submitted']==counts['completed']+counts['cancelled']+counts['expired']
 assert counts['late']==counts['cancelled']+counts['expired']
 driver.shutdown();proc.stdin.close();assert proc.wait(timeout=10)==0;err.close()
 stderr=(a.output/'remote-stderr.log').read_text(); n=counts['submitted']
 assert f'calls={n} notifications={counts["notifications"]}' in stderr,stderr
 assert f'pipeline_published={n} reclaimed={n} reservation_cancelled={n} full={n} dispatched={n}' in stderr,stderr
 save(True)
except BaseException:
 save();proc.kill();proc.wait();err.close();raise

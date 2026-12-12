#!/usr/bin/env python3
"""Independently verify retained accounting; performs no network or device I/O."""
import argparse,json,re
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('output',type=Path);a=p.parse_args()
m=json.loads((a.output/'manifest.json').read_text());rows=[json.loads(x) for x in (a.output/'checkpoints.jsonl').read_text().splitlines()]
assert rows and rows[-1]['passed'] is True
previous=None
for row in rows:
 c=row['counts'];assert c['submitted']==c['completed']+c['cancelled']+c['expired'];assert c['late']==c['cancelled']+c['expired'];assert c['backpressure']==c['submitted'];assert sum(row['latency_log2_us_buckets'])==c['completed']
 assert c['notifications']==(c['submitted']+15)//16
 if previous:
  assert row['elapsed_ns']>=previous['elapsed_ns']
  assert all(c[k]>=previous['counts'][k] for k in c)
 previous=row
last=rows[-1];assert last['elapsed_ns']>=int(m['requested_seconds']*1e9)
stderr=(a.output/'remote-stderr.log').read_text();match=re.search(r'pipeline_published=(\d+) reclaimed=(\d+) reservation_cancelled=(\d+) full=(\d+) dispatched=(\d+)',stderr);assert match
n=last['counts']['submitted'];assert all(int(x)==n for x in match.groups())
match=re.search(r'calls=(\d+) notifications=(\d+)',stderr);assert match and tuple(map(int,match.groups()))==(n,last['counts']['notifications'])
metrics=[json.loads(line.removeprefix('REMOTE_METRICS ')) for line in stderr.splitlines() if line.startswith('REMOTE_METRICS ')]
assert metrics and metrics[-1]['published']==n
for i,row in enumerate(metrics):
 assert row['published']==row['reclaimed'] and row['audited_allocations']==0
 if i: assert row['monotonic_ns']>=metrics[i-1]['monotonic_ns'] and row['published']>=metrics[i-1]['published']
result=dict(passed=True,submitted=n,elapsed_ns=last['elapsed_ns'],checkpoint_count=len(rows),remote_checkpoints=len(metrics),final_remote_metrics=metrics[-1],versions=m['versions'])
(a.output/'verification.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))

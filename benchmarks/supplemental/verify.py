#!/usr/bin/env python3
"""Verify every finite sample and derive nearest-rank summaries from raw CSV."""
import csv
import json
from pathlib import Path
import subprocess
import sys

def quantiles(values):
    values = sorted(values)
    return {f'p{p}_ns': values[(len(values)*p+99)//100-1] for p in (50,95,99)} | {'max_ns': values[-1]}

def verify(root):
    provenance = json.loads((root/'provenance.json').read_text())
    assert len(provenance['runs']) == 15
    assert provenance['before']['nice'] == provenance['after']['nice'] == 19
    report = {'classification': 'Contended Linux host observations; no rankings or physical MCU timing', 'fanout': {}}
    for repetition in range(3):
        thread = [r for r in provenance['runs'] if r['repetition']==repetition and r['kind']=='threadx']
        assert len(thread)==1
        directory = root/thread[0]['directory']
        summary = json.loads((directory/'summary.json').read_text())
        assert summary['warmup_per_mode']==32
        assert summary['host_client_nice']==summary['host_server_nice']==19
        assert summary['tracer_pid']=={'main_before':0,'tasks_before':[0,0],'tasks_after':[0,0]}
        assert set(summary['one_way_readiness'])=={'native_semaphore','aether_endpoint'}
        assert all(v['samples']==256 for k,v in summary['distributions'].items() if k!='clock_pair')
        subprocess.run([sys.executable, Path(__file__).resolve().parent.parent/'rtos/verify.py', directory], check=True)
        runs = [r for r in provenance['runs'] if r['repetition']==repetition and r['kind']=='fanout']
        assert len(runs)==4
        expected=[('aether',1),('native',1),('aether',4),('native',4)]
        expected=expected[repetition:]+expected[:repetition]
        for run, configuration in zip(runs,expected):
            directory=root/run['directory']; summary=json.loads((directory/'summary.json').read_text())
            assert (summary['mode'],summary['consumers'])==configuration
            count=summary['consumers']
            assert summary['tracer_pid']=={'parent_before':0,'parent_after':0,'consumers_before':[0]*count+[-1]*(4-count),'consumers_after':[0]*count+[-1]*(4-count)}
            assert summary['passed'] and summary['samples']==256 and summary['warmups']==32 and summary['nice']==19
            assert summary['payload_bytes']==4096 and summary['payload_copies_in_transport']==0
            assert summary['backpressure_probe']['delivered']==count-1 and summary['backpressure_probe']['rejected']==1
            assert summary['reclaims']==288+(summary['mode']=='aether')
            assert summary['verified_measured_eventfd_successes']=={'writes':512*count,'reads':512*count}
            rows=list(csv.DictReader((directory/'samples.csv').open()))
            assert len(rows)==256
            for index,row in enumerate(rows):
                row={k:int(v) for k,v in row.items()}
                assert row['sample']==index and row['begin_ns']<=row['published_ns']<=row['notified_ns']<=row['reclaimed_ns']
                assert row['publish_ns']==row['published_ns']-row['begin_ns']
                assert row['completion_ns']==row['reclaimed_ns']-row['begin_ns']
                assert row['peak_references']==count+1 and row['final_references']==0
                for i in range(4):
                    assert row['published_ns']<=row[f'read{i}_ns']<=row['reclaimed_ns'] if i<count else row[f'read{i}_ns']==0
            clocks=list(csv.DictReader((directory/'clock.csv').open()))
            assert len(clocks)==128 and [int(v['sample']) for v in clocks]==list(range(128))
            assert all(int(v['pair_ns'])>=0 for v in clocks)
            report['fanout'][run['directory']]={key:quantiles([int(v[key]) for v in rows]) for key in ('publish_ns','completion_ns')}
            report['fanout'][run['directory']]['clock_pair']=quantiles([int(v['pair_ns']) for v in clocks])
    (root/'verified-distributions.json').write_text(json.dumps(report,indent=2)+'\n')
    print('Verified 12 fan-out runs (3072 measured rounds), 3 ThreadX runs, all timestamps, quantiles, reference and cleanup checks')

if __name__=='__main__':
    verify(Path(sys.argv[1]))

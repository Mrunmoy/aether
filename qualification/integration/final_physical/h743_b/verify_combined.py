#!/usr/bin/env python3
"""Independently reconcile actual UART and existing Aether terminal accounting."""
import argparse
import json
from pathlib import Path

def verify(directory):
    p=Path(directory)
    data=(p/'uart.bin').read_text()
    recovery_rows=[line for line in data.splitlines() if line.startswith('H743_RECOVERY ')]
    assert len(recovery_rows)==1, 'exactly one logical recovery terminal required'
    recovery={k:int(v) for k,v in (field.split('=') for field in recovery_rows[0].split()[1:])}
    expected={'accepted':5,'replied':2,'cancelled':1,'expired':1,'transport_failed':1,'collected':5,'duplicate_takes_rejected':5,'stale_responses_rejected':1,'requests_drained':5,'generations':2,'fault_line':0,'executor_callbacks':1}
    assert all(recovery.get(k)==v for k,v in expected.items()), 'logical recovery accounting mismatch'
    assert recovery['cycles']>0
    rows=[line for line in data.splitlines() if line.startswith('H743_COMBINED ')]
    assert len(rows)==1, 'exactly one combined terminal required'
    count={k:int(v) for k,v in (field.split('=') for field in rows[0].split()[1:])}
    terminal=[line for line in data.splitlines() if line.startswith('H743_TERMINAL ')]
    assert len(terminal)==1, 'exactly one Aether terminal required'
    terms=dict(field.split('=') for field in terminal[0].split()[1:])
    n=int(terms['rounds']); assert n>0
    assert count['irq_callbacks']>0 and count['timer_callbacks']>0
    assert count['work_cancelled']==1
    assert count['dispatches']==int(terms['client_steps'])+int(terms['server_steps'])
    assert count['reservation_cancels']==count['buffer_full']==count['zero_copy_reclaims']==n
    assert count['resource_full']==count['typed_length_rejections']==n
    assert count['typed_decodes']==int(terms['payload_checks'])==3*n
    assert count['typed_encode_bytes']==64*n
    assert count['typed_decode_bytes']==58*count['typed_decodes']
    assert int(terms['submitted'])==int(terms['responded'])+int(terms['cancelled'])+int(terms['expired'])==4*n
    assert int(terms['responded'])==2*n and int(terms['cancelled'])==n and int(terms['expired'])==n
    assert int(terms['publications'])==2*n
    assert int(terms['reclaims'])==int(terms['resources_registered'])==2*n
    assert int(terms['deliveries'])==int(terms['payload_checks'])==3*n
    histogram_specs={'rpc_ticks':(65,2*n),'fanout_both_cycles':(33,n),'fanout_partial_cycles':(33,n)}
    histograms={name:{} for name in histogram_specs}
    for line in data.splitlines():
        if not line.startswith('H743_HISTOGRAM '):continue
        values=dict(field.split('=') for field in line.split()[1:])
        name=values['kind'];assert name in histograms
        index=int(values['bin']);value=int(values['count'])
        assert index not in histograms[name] and value>=0
        histograms[name][index]=value
    metrics_rows=[line for line in data.splitlines() if line.startswith('H743_METRICS ')]
    assert len(metrics_rows)==1
    metrics={k:int(v) for k,v in (field.split('=') for field in metrics_rows[0].split()[1:])}
    for name,(bins,total) in histogram_specs.items():
        assert set(histograms[name])==set(range(bins)), 'missing/extra histogram bins'
        assert sum(histograms[name].values())==total, 'histogram total mismatch'
    assert all(value>=0 for value in metrics.values()), 'negative timing metrics'
    assert metrics['rpc_max_ticks'] < 2**64 and metrics['fanout_max_cycles'] < 2**32
    assert metrics['rpc_count']==int(terms['responded'])==2*n
    assert metrics['fanout_count']==int(terms['publications'])==2*n
    assert max(k for k,v in histograms['rpc_ticks'].items() if v)==metrics['rpc_max_ticks'].bit_length()
    assert max(k for name in ('fanout_both_cycles','fanout_partial_cycles') for k,v in histograms[name].items() if v)==metrics['fanout_max_cycles'].bit_length()
    count['histograms']={name:[values[k] for k in range(histogram_specs[name][0])] for name,values in histograms.items()}
    assert data.count('AETHER H743 TERMINAL PASS')==1
    assert 'AETHER H743 TERMINAL FAIL' not in data
    count['logical_recovery']=recovery
    return count
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('directory');args=parser.parse_args()
    print(json.dumps(verify(args.directory),indent=2))

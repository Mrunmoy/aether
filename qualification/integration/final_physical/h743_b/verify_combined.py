#!/usr/bin/env python3
"""Independently reconcile actual UART and existing Aether terminal accounting."""
import argparse
import json
from pathlib import Path

def verify(directory):
    p=Path(directory)
    data=(p/'uart.bin').read_text()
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
    assert int(terms['submitted'])==int(terms['responded'])+int(terms['cancelled'])+int(terms['expired'])==4*n
    assert int(terms['reclaims'])==int(terms['resources_registered'])==2*n
    assert int(terms['deliveries'])==int(terms['payload_checks'])==3*n
    assert data.count('AETHER H743 TERMINAL PASS')==1
    assert 'AETHER H743 TERMINAL FAIL' not in data
    return count
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('directory');args=parser.parse_args()
    print(json.dumps(verify(args.directory),indent=2))

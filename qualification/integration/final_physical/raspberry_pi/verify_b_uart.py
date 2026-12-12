#!/usr/bin/env python3
"""Independently reconcile a finite Pi/Ubuntu/B UART transcript and manifests."""
import argparse
import hashlib
import json
from pathlib import Path


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(directory):
    root = Path(directory)
    relay = json.loads((root/'relay.json').read_text())
    client = json.loads((root/'pi-client.json').read_text())
    identity = json.loads((root/'manifest.json').read_text())
    build = json.loads((root/'build-manifest.json').read_text())
    assert relay['passed'] and client['status'] == 'passed'
    assert client['samples'] == 32 and len(client['rtt_ns']) == 32
    assert client['driver_sha256'] == identity['driver_sha256']
    assert client['generated_sha256'] == identity['generated_sha256']
    assert build['published_version'] == '0.1.0'
    assert build['published_archive_sha256'] == 'b6d2b83c5a4f14c1c9a3440d8e3dc8d21cec643e69b399076ccb909547ddfad2'
    assert digest(root/'firmware.elf') == identity['firmware_sha256'] == build['binary']['sha256']
    assert digest(root/'build-manifest.json') == identity['build_manifest_sha256']
    assert 'AETHER_FLASH_VERIFIED' in (root/'flash.log').read_text()
    assert identity['probe'] == 'E660C0D1C78B2E32'
    tx, rx = (root/'tx.bin').read_bytes(), (root/'rx.bin').read_bytes()
    assert digest(root/'tx.bin') == relay['tx_sha256']
    assert digest(root/'rx.bin') == relay['rx_sha256']
    assert len(tx) == relay['pi_to_uart_bytes'] == client['total_host_tx_bytes']
    assert len(rx) == relay['uart_to_pi_bytes'] == client['total_host_rx_bytes_including_terminal']
    assert rx.endswith(b'AETHER H743 TERMINAL PASS\r\n')
    counts = client['device_counters']
    assert len(counts) == 9 and counts[:3] == [35, 8, 8]
    assert counts[3] == len(tx) and counts[4] == len(rx)-84-27
    assert counts[5] >= 1 and counts[6] >= 1 and counts[7] >= 250
    assert client['bidirectional_rpc_application_bytes'] == 32*16
    assert client['measurement_elapsed_ns'] > 0
    return dict(passed=True, copies=35, measured_copies=32, notifications=8,
                tx_bytes=len(tx), rx_bytes=len(rx), firmware_sha256=identity['firmware_sha256'],
                topology=relay['topology'], scope='new finite Aether-only distributed UART path')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    result = verify(args.directory)
    (args.directory/'verification.json').write_text(json.dumps(result, indent=2)+'\n')
    print(json.dumps(result))

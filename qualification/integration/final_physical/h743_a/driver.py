#!/usr/bin/env python3
"""Native USB generated RPC/DMA qualification; explicit H743-A endpoint only."""
import argparse
import array
import fcntl
import importlib.util
import json
import math
import os
from pathlib import Path
import resource
import struct
import sys
import termios
import time
import tty
import protocol

DEVICE = '/dev/serial/by-id/usb-Aether_Aether_H743-A_Qualification_383033510E00170035-if00'

class NativeLink(protocol.Link):
    def __init__(self, api, recovery):
        self.api, self.recovery = api, recovery
        self.recovery_results = []
        self.fd = None
        self.open()
        super().__init__(self.fd, self.fd)

    def open(self):
        self.fd = os.open(DEVICE, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        fcntl.ioctl(self.fd, termios.TIOCEXCL)
        tty.setraw(self.fd)
        protocol.assert_dtr(self.fd)

    def recover(self, client):
        value = 0xa743 if self.recovery else 0
        self.send(client.send_note({'value': value}))
        if client.accept_frame(self.frame()) != ('note', {'value': value}):
            raise RuntimeError('recovery notification mismatch')
        if not self.recovery:
            return
        partial = self.api.encode_frame(3, 77, 1000002, 42,
                    self.api.encode_copy_request({'data': [11]}))[:20]
        self.send(partial)
        started = time.monotonic()
        deadline = started + 8
        while Path(DEVICE).exists() and time.monotonic() < deadline:
            time.sleep(.01)
        if Path(DEVICE).exists():
            raise RuntimeError('native USB did not disconnect')
        disconnected = time.monotonic()
        os.close(self.fd)
        self.fd = None
        while not Path(DEVICE).exists() and time.monotonic() < deadline:
            time.sleep(.02)
        if not Path(DEVICE).exists():
            raise RuntimeError('native USB did not re-enumerate')
        self.open()
        self.rx = self.tx = self.fd
        self.recovery_results.append({
            'mechanism': 'USB controller soft disconnect/re-enable and native re-enumeration; no cable removal',
            'disconnect_s': disconnected - started,
            'reopen_s': time.monotonic() - started,
            'partial_envelope_bytes': 20})

    def close(self):
        if self.fd is not None:
            os.close(self.fd)
            self.fd = None


def resident_kib():
    for line in Path('/proc/self/status').read_text().splitlines():
        if line.startswith('VmRSS:'):
            return int(line.split()[1])
    raise RuntimeError('host resident-memory observation unavailable')


def endurance(api, link, seconds, directory, recovery_interval):
    """One continuous host-monotonic interval; startup/preflight excluded."""
    client = api.Client(77, capacity=8)
    link.send(client.negotiate())
    if client.accept_frame(link.frame()) != 'negotiated':
        raise RuntimeError('negotiation failed')
    copies = notices = 0
    histogram = array.array('Q', [0]) * 65536
    maximum_ns = 0
    peak_sampled_resident_kib = resident_kib()
    begin = time.monotonic()
    cpu_begin = time.process_time()
    checkpoint = begin + 60
    next_recovery = begin + recovery_interval if recovery_interval else math.inf
    results = directory / 'checkpoints.jsonl'

    def rpc(method, request):
        ticket, frame = getattr(client, 'submit_' + method)(request)
        link.send(frame)
        if client.accept_frame(link.frame()) != ticket:
            raise RuntimeError('response correlation mismatch')
        result = client.collect(ticket)
        if result.state != 'completed':
            raise RuntimeError('nonterminal response')
        return result

    def counters(method):
        before_rx = link.received
        response = rpc(method, {})
        values = response.value['counters']
        if response.remote_status != 0 or len(values) != 9:
            raise RuntimeError('invalid counter response')
        if values[:3] != [copies, notices, notices] or values[3:5] != [link.sent, before_rx]:
            raise RuntimeError('exact handler/delivery/wire accounting mismatch: ' + repr(values))
        return values

    with (directory / 'latency-u64le-ns.bin').open('wb') as raw, results.open('w') as log:
        log.write(json.dumps({'start_monotonic': begin, 'required_seconds': seconds,
                             'startup_excluded': True}) + '\n')
        log.flush()
        while time.monotonic() - begin < seconds:
            payload = [(copies + index) & 255 for index in range(8)]
            start = time.perf_counter_ns()
            response = rpc('copy', {'data': payload})
            latency = time.perf_counter_ns() - start
            if response.remote_status != 7 or response.value != {'result': payload}:
                raise RuntimeError('DMA payload/status mismatch')
            copies += 1
            raw.write(struct.pack('<Q', latency))
            histogram[min(65535, (latency + 999) // 1000)] += 1
            maximum_ns = max(maximum_ns, latency)
            if copies % 4 == 0:
                link.send(client.send_note({'value': copies}))
                if client.accept_frame(link.frame()) != ('note', {'value': copies}):
                    raise RuntimeError('typed publication mismatch')
                notices += 1
            now = time.monotonic()
            if now >= next_recovery:
                link.recover(client)
                notices += 1
                next_recovery += recovery_interval
            if now >= checkpoint:
                values = counters('stats')
                peak_sampled_resident_kib = max(peak_sampled_resident_kib, resident_kib())
                record = dict(elapsed_s=time.monotonic() - begin, copies=copies,
                    notices=notices, counters=values,
                    cpu_seconds=time.process_time() - cpu_begin,
                    sampled_resident_kib=resident_kib(),
                    inherited_process_highwater_kib=resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,
                    recoveries=len(link.recovery_results))
                log.write(json.dumps(record) + '\n')
                log.flush(); raw.flush()
                os.fsync(log.fileno()); os.fsync(raw.fileno())
                print(json.dumps(record), flush=True)
                checkpoint += 60
        stop = time.monotonic()
        values = counters('finish')
        link.terminal()
        raw.flush(); os.fsync(raw.fileno())
        elapsed = stop - begin
        if elapsed < seconds:
            raise RuntimeError('short campaign')
        percentiles = {}
        for name, fraction in [('p50', .5), ('p95', .95), ('p99', .99)]:
            threshold = math.ceil(copies * fraction)
            total = 0
            for index, count in enumerate(histogram):
                total += count
                if total >= threshold:
                    percentiles[name] = {'upper_bound_ns': index * 1000,
                                         'overflow_bucket': index == 65535}
                    break
        result = dict(status='passed', required_seconds=seconds,
            start_monotonic=begin, stop_monotonic=stop, elapsed_seconds=elapsed,
            requests=copies, responses=copies, local_cancellations=0, local_expiries=0,
            typed_notifications=notices, device_counters=values,
            expected_dma_transfers=2 * copies, expected_reservation_cancellations=copies,
            expected_device_owned_rejections=2 * copies, expected_reclaims=copies,
            latency_histogram_1us_percentiles=percentiles, latency_max_ns=maximum_ns,
            latency_sample_count=copies, requests_per_second=copies / elapsed,
            host_cpu_seconds=time.process_time() - cpu_begin,
            host_peak_sampled_resident_kib=max(peak_sampled_resident_kib, resident_kib()),
            inherited_process_highwater_kib=resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,
            recoveries=link.recovery_results,
            scope='native USB transport and DMA; RPC cancellation/expiry belongs to separate combined workload')
        log.write(json.dumps({'terminal': result}) + '\n')
        log.flush(); os.fsync(log.fileno())
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--generated', type=Path, required=True)
    parser.add_argument('--firmware', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--samples', type=int, default=128)
    parser.add_argument('--seconds', type=float, default=0)
    parser.add_argument('--recover-every', type=float, default=3600)
    parser.add_argument('--recovery', action='store_true')
    args = parser.parse_args()
    if args.seconds < 0 or args.seconds > 32400 or args.samples < 1 or args.samples > 512:
        parser.error('seconds must be 0..32400 and samples 1..512')
    if args.seconds and args.recover_every and args.recover_every < 2:
        parser.error('recovery interval must be zero or >=2 seconds')
    args.out.mkdir(parents=True, exist_ok=False)
    spec = importlib.util.spec_from_file_location('aether_usb_echo', args.generated)
    api = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = api
    spec.loader.exec_module(api)
    manifest = dict(device=DEVICE, mode='physical_native_usb_dma',
        firmware_sha256=protocol.digest(args.firmware),
        generated_sha256=protocol.digest(args.generated),
        driver_sha256=protocol.digest(__file__), protocol_sha256=protocol.digest(protocol.__file__),
        arguments=vars(args) | {'generated': str(args.generated), 'firmware': str(args.firmware), 'out': str(args.out)})
    (args.out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    link = None
    with open('/tmp/aether-1029-native.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        try:
            link = NativeLink(api, args.recovery)
            result = endurance(api, link, args.seconds, args.out, args.recover_every) if args.seconds else protocol.run(api, link, args.samples)
            result.update(recovery=link.recovery_results, **manifest)
            (args.out / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
            print(json.dumps({k:v for k,v in result.items() if k != 'rtt_ns'}, indent=2), flush=True)
        except BaseException as error:
            (args.out / 'FAILED.json').write_text(json.dumps({'error': repr(error), 'monotonic': time.monotonic()}, indent=2) + '\n')
            raise
        finally:
            if link is not None:
                link.close()

if __name__ == '__main__':
    main()

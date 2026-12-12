#!/usr/bin/env python3
"""Shared generated-Python framing and exact terminal checks for native USB."""
import argparse
import array
import fcntl
import hashlib
import importlib.util
import json
import math
import os
from pathlib import Path
import select
import subprocess
import sys
import termios
import time
import tty



def assert_dtr(fd):
    """Linux CDC ACM modem control: require observed DTR, never assume open asserted it."""
    flag = array.array('i', [termios.TIOCM_DTR])
    fcntl.ioctl(fd, termios.TIOCMBIS, flag)
    observed = array.array('i', [0])
    fcntl.ioctl(fd, termios.TIOCMGET, observed, True)
    if not observed[0] & termios.TIOCM_DTR:
        raise RuntimeError('physical serial DTR did not assert')
    return True


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


class Link:
    def __init__(self, rx, tx):
        self.rx, self.tx = rx, tx
        os.set_blocking(rx, False)
        os.set_blocking(tx, False)
        self.buffer = bytearray()
        self.sent = self.received = self.write_calls = self.read_calls = 0

    def send(self, data):
        deadline = time.monotonic() + 3
        position = 0
        chunks = (1, 2, 3, 5, 8)
        while position < len(data):
            if time.monotonic() >= deadline:
                raise TimeoutError('write deadline')
            if not select.select([], [self.tx], [], .05)[1]:
                continue
            try:
                count = os.write(self.tx, data[position:position + chunks[self.write_calls % 5]])
            except (BlockingIOError, InterruptedError):
                continue
            if count <= 0:
                raise RuntimeError('write closed')
            self.write_calls += 1
            self.sent += count
            position += count

    def need(self, size, deadline):
        while len(self.buffer) < size:
            if time.monotonic() >= deadline:
                raise TimeoutError('read deadline')
            if not select.select([self.rx], [], [], .05)[0]:
                continue
            try:
                data = os.read(self.rx, min(7, size - len(self.buffer)))
            except (BlockingIOError, InterruptedError):
                continue
            if not data:
                raise RuntimeError('read closed')
            self.received += len(data)
            self.read_calls += 1
            self.buffer.extend(data)

    def frame(self):
        deadline = time.monotonic() + 3
        self.need(32, deadline)
        if self.buffer[:4] != b'ATHR':
            raise ValueError('non-envelope bytes before response; wrong firmware or leftover console output')
        length = int.from_bytes(self.buffer[28:32], 'little')
        if length > 64:
            raise ValueError('invalid response payload length')
        total = 36 + length
        self.need(total, deadline)
        frame = bytes(self.buffer[:total])
        del self.buffer[:total]
        return frame

    def terminal(self):
        expected = b'AETHER H743 TERMINAL PASS\r\n'
        self.need(len(expected), time.monotonic() + 3)
        if bytes(self.buffer[:len(expected)]) != expected:
            raise ValueError('missing successful terminal')
        del self.buffer[:len(expected)]


def run(api, link, samples):
    client = api.Client(77, capacity=8)
    link.send(client.negotiate())
    if client.accept_frame(link.frame()) != 'negotiated':
        raise ValueError('negotiation failed')
    copies = notices = 0
    def rpc(method, value):
        ticket, frame = getattr(client, 'submit_' + method)(value)
        link.send(frame)
        if client.accept_frame(link.frame()) != ticket:
            raise ValueError('wrong correlation')
        result = client.collect(ticket)
        if result.state != 'completed' or (method != 'copy' and result.remote_status != 0):
            raise ValueError('RPC did not complete')
        return result
    def copy(payload):
        nonlocal copies
        result = rpc('copy', {'data': payload})
        if result.remote_status != 7 or result.value != {'result': payload}:
            raise ValueError('copy status/integrity')
        copies += 1
    copy([1, 2, 3])
    # Ordinary parser rejection test: damaged CRC, then a complete valid request.
    damaged = bytearray(api.encode_frame(3, 77, 1000000, 42, api.encode_copy_request({'data': [9]})))
    damaged[-1] ^= 1
    link.send(damaged)
    copy([4, 5])
    # Stop after a partial envelope. Explicit firmware idle reset must permit recovery.
    interrupted = api.encode_frame(3, 77, 1000001, 42, api.encode_copy_request({'data': [10]}))
    link.send(interrupted[:20])
    time.sleep(.4)
    copy([6])
    if hasattr(link, 'recover'):
        link.recover(client)
        notices += 1
    before = rpc('stats', {}).value['counters']
    if before[0] != copies or before[5] < 1 or before[6] < 1:
        raise ValueError('rejection/reset coverage or unexpected handler call')
    raw = []
    begin = time.perf_counter_ns()
    start_sent, start_received = link.sent, link.received
    for index in range(samples):
        payload = [(index + byte) & 255 for byte in range(8)]
        start = time.perf_counter_ns()
        copy(payload)
        raw.append(time.perf_counter_ns() - start)
        if index % 4 == 0:
            link.send(client.send_note({'value': index}))
            if client.accept_frame(link.frame()) != ('note', {'value': index}):
                raise ValueError('notification identity/integrity')
            notices += 1
    elapsed = time.perf_counter_ns() - begin
    wire_sent, wire_received = link.sent - start_sent, link.received - start_received
    pre_finish_rx = link.received
    counters = rpc('finish', {}).value['counters']
    # Finish snapshot includes its received bytes, excludes its own queued response.
    if len(counters) != 9 or counters[:3] != [copies, notices, notices]:
        raise ValueError('exact handler/notification terminal accounting')
    if counters[3] != link.sent or counters[4] != pre_finish_rx:
        raise ValueError('exact device/host byte accounting')
    if counters[5] < 1 or counters[6] < 1 or counters[7] < 250:
        raise ValueError('terminal recovery coverage')
    link.terminal()
    ordered = sorted(raw)
    return dict(samples=samples, rtt_ns=raw,
        rtt_nearest_rank_ns={label: ordered[math.ceil(samples * q) - 1]
                            for label, q in [('p50', .50), ('p95', .95), ('p99', .99), ('max', 1)]},
        measurement_elapsed_ns=elapsed, measurement_wire_tx_bytes=wire_sent,
        measurement_wire_rx_bytes=wire_received,
        bidirectional_rpc_application_bytes=16 * samples,
        rpc_application_bytes_per_second=16 * samples * 1e9 / elapsed,
        wire_bytes_per_second=(wire_sent + wire_received) * 1e9 / elapsed,
        device_counters=counters, total_host_tx_bytes=link.sent,
        total_host_rx_bytes_including_terminal=link.received,
        host_write_calls=link.write_calls, host_read_calls=link.read_calls,
        status='passed')

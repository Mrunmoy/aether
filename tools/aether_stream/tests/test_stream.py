from collections import deque
import selectors
import socket
import subprocess
import time
import os
import pty
import termios
import tty

import pytest

if os.environ.get("AETHER_STREAM_PACKAGE_PREFIX"):
    from pathlib import Path
    import aether_stream
    from aether_stream import Backpressure, FDIO, StreamClient, StreamError
    assert Path(aether_stream.__file__).resolve().is_relative_to(
        Path(os.environ["AETHER_STREAM_PACKAGE_PREFIX"]).resolve())
else:
    from tools.aether_stream import Backpressure, FDIO, StreamClient, StreamError


class MemoryIO:
    def __init__(self):
        self.input = bytearray()
        self.output = bytearray()
        self.writes = deque()
        self.eof = False
        self.limit = 3

    def read(self, capacity):
        if not self.input:
            return b"" if self.eof else None
        size = min(capacity, len(self.input), self.limit)
        data = bytes(self.input[:size])
        del self.input[:size]
        return data

    def write(self, data):
        if self.writes:
            result = self.writes.popleft()
            if isinstance(result, Exception):
                raise result
            if result is None:
                return None
            size = result
        else:
            size = min(2, len(data))
        self.output.extend(data[:size])
        return size


def ready(api, io=None):
    client = api.Client(77, capacity=2)
    io = io or MemoryIO()
    driver = StreamClient(client, io)
    driver.negotiate(100)
    while driver.tx_pending:
        driver.step(tick=0, readable=False)
    offer = api.decode_frame(bytes(io.output))
    io.output.clear()
    io.input.extend(api.encode_frame(4, 77, offer[2], 0, bytes.fromhex("00000000010000004000000000000000")))
    events = []
    while io.input:
        progress = driver.step(tick=0)
        events.extend(progress.events)
    assert events == ["negotiated"]
    return client, io, driver


def response(api, ticket, data):
    return api.encode_frame(4, ticket.generation, ticket.correlation, 42,
                            (7).to_bytes(4, "little") + api.encode_copy_response({"result": data}))


def test_partial_write_busy_and_correlated_frames(generated):
    _, api = generated
    client, io, driver = ready(api)
    first = driver.submit("copy", {"data": [1, 2]}, deadline=50)
    next_id = client._next
    with pytest.raises(Backpressure):
        driver.submit("copy", {"data": [3]})
    assert client._next == next_id
    io.writes.extend([None, InterruptedError(), 1])
    assert driver.step(tick=1, readable=False).would_block == 1
    assert driver.step(tick=1, readable=False).interrupted == 1
    assert driver.step(tick=1, readable=False, write_budget=1).written == 1
    while driver.tx_pending:
        driver.step(tick=1, readable=False)
    assert api.decode_frame(bytes(io.output))[4] == api.encode_copy_request({"data": [1, 2]})
    io.output.clear()
    second = driver.submit("copy", {"data": []})
    assert second.correlation == first.correlation + 1
    while driver.tx_pending:
        driver.step(tick=2, readable=False)
    io.input.extend(response(api, second, []) + response(api, first, [1, 2]))
    completed = []
    while io.input:
        result = driver.step(tick=2, read_budget=5, frame_budget=1, call_budget=2)
        assert result.read <= 5 and result.calls <= 2 and result.frames <= 1
        completed.extend(result.events)
    assert completed == [second, first]
    assert client.collect(first).value == {"result": [1, 2]}
    assert client.collect(second).value == {"result": []}
    assert driver.rx_buffered == 0 and driver.selector_events == selectors.EVENT_READ


def test_rejected_semantics_timeout_and_late(generated):
    _, api = generated
    client, io, driver = ready(api)
    ticket = driver.submit("copy", {"data": []}, deadline=10)
    while driver.tx_pending:
        driver.step(tick=0, readable=False)
    wrong = api.encode_frame(4, 78, ticket.correlation, 42, b"\0" * 4)
    io.input.extend(wrong)
    rejected = []
    while io.input:
        rejected.extend(driver.step(tick=1).rejected)
    assert rejected and "stale" in rejected[0] and client.poll(ticket).state == "pending"
    driver.advance(10)
    assert client.poll(ticket).state == "timed_out"
    io.input.extend(response(api, ticket, []))
    rejected = []
    while io.input:
        rejected.extend(driver.step(tick=10).rejected)
    assert rejected and driver.state == "active"
    assert client.collect(ticket).state == "timed_out"
    with pytest.raises(ValueError, match="backward"):
        driver.advance(9)


@pytest.mark.parametrize("failure", ["eof", "io", "crc", "size"])
def test_failure_retires_pending_and_reconnect(generated, failure):
    _, api = generated
    client, io, driver = ready(api)
    ticket = driver.submit("copy", {"data": [1]})
    if failure == "io":
        io.writes.append(OSError("disconnected"))
    elif failure == "eof":
        io.eof = True
    elif failure == "crc":
        damaged = bytearray(response(api, ticket, [1])); damaged[-1] ^= 1
        io.input.extend(damaged)
    else:
        damaged = bytearray(response(api, ticket, [1])); damaged[28:32] = (65).to_bytes(4, "little")
        io.input.extend(damaged[:32])
    for _ in range(100):
        result = driver.step(tick=0)
        if result.state == "failed":
            break
    assert driver.state == "failed" and driver.error
    assert driver.tx_pending == 0 and driver.rx_buffered == 0 and driver.selector_events == 0
    assert client.poll(ticket).state == "transport_failure"
    with pytest.raises(ValueError, match="fresh"):
        driver.reconnect(api.Client(77), MemoryIO())
    driver.reconnect(api.Client(78), MemoryIO())
    assert driver.state == "active" and client.collect(ticket).state == "transport_failure"
    driver.negotiate(2)
    driver.advance(2)
    assert driver.state == "failed" and "deadline" in driver.error


def test_cancel_shutdown_and_budgets(generated):
    _, api = generated
    client, io, driver = ready(api)
    ticket = driver.submit("copy", {"data": [1]})
    before = driver.tx_pending
    client.cancel(ticket)
    result = driver.step(tick=1, read_budget=0, write_budget=0, frame_budget=0, call_budget=0)
    assert result.calls == 0 and driver.tx_pending == before
    assert client.collect(ticket).state == "cancelled"
    driver.shutdown()
    assert driver.state == "stopped" and not driver.tx_pending
    with pytest.raises(StreamError):
        driver.submit("copy", {"data": []})
    with pytest.raises(ValueError):
        driver.step(tick=2, frame_budget=65)


class ShortIO(FDIO):
    def read(self, capacity):
        return super().read(min(3, capacity))

    def write(self, data):
        return super().write(data[:2])


@pytest.mark.parametrize("transport", ["socketpair", "pty"])
def test_generated_c99_service_with_selector(service, generated, transport):
    _, api = generated
    sockets = []
    if transport == "socketpair":
        parent, child = socket.socketpair()
        sockets = [parent, child]
        descriptor, peer = parent.fileno(), child.fileno()
    else:
        descriptor, peer = pty.openpty()
        tty.setraw(peer, termios.TCSANOW)
    process = subprocess.Popen([str(service)], stdin=peer, stdout=peer, stderr=subprocess.PIPE)
    if transport == "socketpair":
        child.close()
    else:
        os.close(peer)
    os.set_blocking(descriptor, False)
    driver = StreamClient(api.Client(77, capacity=2), ShortIO(descriptor))
    selector = selectors.DefaultSelector()
    selector.register(descriptor, driver.selector_events)
    tick = lambda: time.monotonic_ns()
    deadline = tick() + 5_000_000_000
    events = []
    def until(predicate):
        while not predicate():
            current = tick()
            assert current < deadline, "finite selector deadline"
            driver.advance(current)
            assert driver.state == "active", driver.error
            selector.modify(descriptor, driver.selector_events)
            for _, mask in selector.select(0.01):
                progress = driver.step(tick=tick(), readable=bool(mask & selectors.EVENT_READ),
                                       writable=bool(mask & selectors.EVENT_WRITE), call_budget=8)
                events.extend(progress.events)
                assert not progress.rejected and progress.state == "active", progress
    try:
        driver.negotiate(deadline)
        until(lambda: "negotiated" in events)
        first = driver.submit("copy", {"data": list(range(8))}, deadline)
        with pytest.raises(Backpressure):
            driver.submit("copy", {"data": []}, deadline)
        until(lambda: not driver.tx_pending)
        second = driver.submit("copy", {"data": []}, deadline)
        until(lambda: driver.client.poll(first).state == "completed" and driver.client.poll(second).state == "completed")
        assert driver.client.collect(first).value == {"result": list(range(8))}
        assert driver.client.collect(second).remote_status == 7
        driver.notify("note", {"value": 99})
        until(lambda: ("note", {"value": 99}) in events)
        driver.shutdown()
    finally:
        selector.close()
        if transport == "socketpair":
            parent.close()
        else:
            os.close(descriptor)
        try:
            returncode = process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill(); process.wait()
            raise
        stderr = process.stderr.read().decode()
        assert returncode == 0, stderr
        assert "calls=2 notifications=1" in stderr


def test_partial_frame_deadline(generated):
    _, api = generated
    io = MemoryIO()
    driver = StreamClient(api.Client(77), io, frame_timeout=5)
    io.input.extend(b"AT")
    driver.step(tick=10)
    assert driver.rx_buffered == 2
    assert driver.advance(14) == "active"
    assert driver.advance(15) == "failed"
    assert driver.rx_buffered == 0 and "partial frame" in driver.error
    driver.reconnect(api.Client(78), MemoryIO())
    assert driver._frame_timeout == 5


@pytest.mark.parametrize("kind", ["bool", "negative", "large", "read_overrun", "reentrant"])
def test_invalid_callback_contract(generated, kind):
    _, api = generated
    client, io, driver = ready(api)
    ticket = driver.submit("copy", {"data": []})
    if kind == "read_overrun":
        io.read = lambda capacity: b"x" * (capacity + 1)
    elif kind == "reentrant":
        io.write = lambda data: driver.advance(1)
    else:
        io.write = lambda data: {"bool": False, "negative": -1, "large": len(data) + 1}[kind]
    assert driver.step(tick=1).state == "failed"
    assert client.collect(ticket).state == "transport_failure"


def test_cli_actual_generated_service(generated, service, stream_launcher):
    import json
    from pathlib import Path
    import sys
    directory, _ = generated
    host, peer = socket.socketpair()
    host.setblocking(False)
    firmware = subprocess.Popen([str(service)], stdin=peer, stdout=peer, stderr=subprocess.PIPE)
    peer.close()
    try:
        result = subprocess.run([sys.executable, str(stream_launcher), "--module",
                                 str(directory / "echo_core.py"), "--fd", str(host.fileno()),
                                 "--generation", "77", "--method", "copy", "--request",
                                 '{"data":[1,2,255]}', "--timeout-ms", "5000"],
                                cwd=Path(__file__).resolve().parents[3], pass_fds=(host.fileno(),),
                                capture_output=True, text=True, timeout=10)
        assert result.returncode == 0, result.stderr + result.stdout
        output = json.loads(result.stdout)
        assert output["state"] == "completed" and output["remote_status"] == 7
        assert output["value"] == {"result": [1, 2, 255]}
        assert host.fileno() >= 0  # CLI borrowed it; caller still owns its copy.
    finally:
        host.close()
        firmware.communicate(timeout=5)
        if firmware.poll() is None:
            firmware.kill()

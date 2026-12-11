"""No threads, waits, sockets, timers or implicit reconnection are created here."""
from dataclasses import dataclass
import os
import selectors
import zlib


class StreamError(RuntimeError):
    """Invalid driver operation or stopped session."""


class Backpressure(StreamError):
    """Single TX frame is still owned by the driver; submission was not called."""


@dataclass(frozen=True)
class Progress:
    state: str
    read: int = 0
    written: int = 0
    calls: int = 0
    frames: int = 0
    would_block: int = 0
    interrupted: int = 0
    events: tuple = ()
    rejected: tuple = ()
    error: str = ""


class FDIO:
    """Borrow an already nonblocking descriptor. Never closes or configures it.

    The caller owns descriptor lifetime, terminal configuration and selector waits.
    EOF is b''; BlockingIOError/InterruptedError remain explicit to the driver.
    Native socket/fd and PTY execution is qualified on Linux, not Windows handles.
    """
    def __init__(self, fd):
        if type(fd) is not int or fd < 0 or os.get_blocking(fd):
            raise ValueError("FDIO requires an existing nonblocking descriptor")
        self.fd = fd

    def read(self, capacity):
        return os.read(self.fd, capacity)

    def write(self, data):
        return os.write(self.fd, data)

    def fileno(self):
        return self.fd


def _bound(value, maximum, label):
    if type(value) is not int or not 0 <= value <= maximum:
        raise ValueError(f"{label} outside 0..{maximum}")


class StreamClient:
    """Borrow a fresh generated core_python Client and synchronous nonblocking I/O.

    I/O callbacks must not reenter, wait, retain buffer views, or mutate the client.
    read(capacity) returns bytes (b'' EOF), None/would-block, or raises an I/O error.
    write(view) returns an accepted prefix length, or None/would-block. An exception
    must not hide an accepted prefix. Serialized calls only; no concurrency claim.
    One TX frame (<=100 bytes) and one fixed RX buffer (<=100 bytes) are retained.
    Returned event tuples are caller-owned, never queued internally.
    """
    def __init__(self, client, io, *, frame_timeout=None):
        if not callable(getattr(io, "read", None)) or not callable(getattr(io, "write", None)):
            raise ValueError("read/write callbacks required")
        if type(client.generation) is not int or not 1 <= client.generation < 2**64 or not 16 <= client.max_payload <= 64:
            raise ValueError("invalid generated client configuration")
        if frame_timeout is not None:
            _bound(frame_timeout, 2**64 - 1, "frame timeout")
            if frame_timeout == 0:
                raise ValueError("frame timeout must be positive")
        self._frame_timeout = frame_timeout
        self._rx_started = None
        self.client = client
        self.io = io
        self._generation = client.generation
        self._rx = bytearray(client.max_payload + 36)
        self._rx_size = 0
        self._expected = None
        self._tx = b""
        self._tx_offset = 0
        self._deadline = None
        self._tick = 0
        self._state = "active"
        self._error = ""
        self._stepping = False

    @property
    def state(self):
        return self._state

    @property
    def error(self):
        return self._error

    @property
    def tx_pending(self):
        return len(self._tx) - self._tx_offset

    @property
    def rx_buffered(self):
        return self._rx_size

    @property
    def selector_events(self):
        if self._state != "active":
            return 0
        return selectors.EVENT_READ | (selectors.EVENT_WRITE if self.tx_pending else 0)

    def _available(self):
        if self._stepping:
            raise StreamError("reentrant stream operation")
        if self._state != "active":
            raise StreamError("session is stopped; reconnect explicitly")
        if self.tx_pending:
            raise Backpressure("single TX frame still pending")

    def _queue(self, frame):
        if type(frame) is not bytes or not 36 <= len(frame) <= len(self._rx):
            self._fail("generated client returned an invalid TX frame")
            raise StreamError(self._error)
        self._tx, self._tx_offset = frame, 0

    def negotiate(self, deadline):
        self._available()
        _bound(deadline, 2**64 - 1, "negotiation deadline")
        if deadline <= self._tick:
            raise ValueError("negotiation deadline must be in the future")
        self._queue(self.client.negotiate())
        self._deadline = deadline

    def submit(self, method, value, deadline=None):
        self._available()  # Before generated submission: busy TX consumes no identity.
        if not isinstance(method, str) or not method.isidentifier() or method.startswith('_'):
            raise ValueError("expected generated method name")
        submit = getattr(self.client, "submit_" + method, None)
        if not callable(submit):
            raise ValueError("unknown generated method")
        ticket, frame = submit(value, deadline=deadline)
        self._queue(frame)
        return ticket

    def notify(self, event, value):
        self._available()
        if not isinstance(event, str) or not event.isidentifier() or event.startswith('_'):
            raise ValueError("expected generated notification name")
        send = getattr(self.client, "send_" + event, None)
        if not callable(send):
            raise ValueError("unknown generated notification")
        self._queue(send(value))

    def advance(self, tick):
        if self._stepping:
            raise StreamError("reentrant stream operation")
        _bound(tick, 2**64 - 1, "monotonic tick")
        if tick < self._tick:
            raise ValueError("monotonic tick moved backward")
        self._tick = tick
        if self._state == "active":
            self.client.expire(tick)
            if self._deadline is not None and tick >= self._deadline:
                self._fail("negotiation deadline expired")
            elif (self._frame_timeout is not None and self._rx_started is not None
                  and tick - self._rx_started >= self._frame_timeout):
                self._fail("partial frame deadline expired")
        return self._state

    def _fail(self, reason):
        self.client.shutdown("transport_failure")
        self._state, self._error = "failed", str(reason)
        self._tx, self._tx_offset = b"", 0
        self._rx_size, self._expected, self._deadline = 0, None, None
        self._rx_started = None

    def abort(self, reason="caller reported transport failure"):
        if self._stepping:
            raise StreamError("reentrant stream operation")
        if self._state == "active":
            self._fail(reason)

    def shutdown(self):
        if self._stepping:
            raise StreamError("reentrant stream operation")
        if self._state == "active":
            self.client.shutdown()
            self._state = "stopped"
            self._tx, self._tx_offset = b"", 0
            self._rx_size, self._expected, self._deadline = 0, None, None
            self._rx_started = None

    def reconnect(self, client, io):
        if self._stepping or self._state == "active":
            raise StreamError("stop old session before reconnect")
        if client is self.client or client.generation == self._generation or io is self.io:
            raise ValueError("reconnect requires a fresh client, transport and generation")
        # Validate before replacing anything. Old terminal entries remain on old client.
        fresh = StreamClient(client, io, frame_timeout=self._frame_timeout)
        self.__dict__.update(fresh.__dict__)

    def step(self, *, tick, readable=True, writable=True, read_budget=4096,
             write_budget=4096, frame_budget=16, call_budget=32):
        """Progress without waiting; at most one write plus bounded reads per call.

        Honor returned state/events/rejections. Use selector_events to modify a
        caller-owned selector registration, and call advance on timer-only turns.
        Framing/CRC/EOF/I/O failures retire pending work as transport_failure.
        Semantically rejected complete envelopes are reported; deadlines still
        govern their unmatched pending requests. Cancellation/timeout never retracts
        an accepted TX frame or implies remote cancellation.
        """
        for value, maximum, label in ((read_budget, 65536, "read budget"),
                                      (write_budget, 65536, "write budget"),
                                      (frame_budget, 64, "frame budget"),
                                      (call_budget, 1024, "call budget")):
            _bound(value, maximum, label)
        self.advance(tick)
        if self._state != "active":
            return Progress(self._state, error=self._error)
        self._stepping = True
        read = written = calls = frames = blocked = interrupted = 0
        events, rejected = [], []
        try:
            if writable and self.tx_pending and write_budget and call_budget:
                count = min(self.tx_pending, write_budget)
                calls += 1
                try:
                    accepted = self.io.write(memoryview(self._tx)[self._tx_offset:self._tx_offset + count])
                    if accepted is None or (type(accepted) is int and accepted == 0):
                        blocked += 1
                    elif type(accepted) is not int or not 0 < accepted <= count:
                        self._fail("write callback returned invalid prefix length")
                    else:
                        written += accepted
                        self._tx_offset += accepted
                        if not self.tx_pending:
                            self._tx, self._tx_offset = b"", 0
                except BlockingIOError:
                    blocked += 1
                except InterruptedError:
                    interrupted += 1
                except Exception as error:
                    self._fail("write failure: " + str(error))
            while self._state == "active" and frames < frame_budget:
                if self._rx_size >= 32 and self._expected is None:
                    header = self._rx
                    size = int.from_bytes(header[28:32], "little")
                    if (header[:4] != b"ATHR" or header[4] != 1 or not 1 <= header[5] <= 5 or
                            header[6:8] != b"\0\0" or not any(header[8:16]) or size > self.client.max_payload):
                        self._fail("malformed or over-limit frame header")
                        break
                    self._expected = size + 36
                if self._expected is not None and self._rx_size == self._expected:
                    frame = bytes(self._rx[:self._rx_size])
                    self._rx_size, self._expected = 0, None
                    self._rx_started = None
                    frames += 1
                    if zlib.crc32(frame[:-4]) != int.from_bytes(frame[-4:], "little"):
                        self._fail("frame integrity failure")
                        break
                    try:
                        event = self.client.accept_frame(frame)
                        events.append(event)
                        if event == "negotiated":
                            self._deadline = None
                    except ValueError as error:
                        rejected.append(str(error))
                    continue
                if not readable or read >= read_budget or calls >= call_budget:
                    break
                capacity = min((self._expected or 32) - self._rx_size, read_budget - read)
                calls += 1
                try:
                    data = self.io.read(capacity)
                    if data is None:
                        blocked += 1
                        break
                    if type(data) not in (bytes, bytearray) or len(data) > capacity:
                        self._fail("read callback exceeded requested capacity or returned non-bytes")
                        break
                    if not data:
                        self._fail("peer closed byte stream")
                        break
                    if self._rx_size == 0:
                        self._rx_started = self._tick
                    self._rx[self._rx_size:self._rx_size + len(data)] = data
                    self._rx_size += len(data)
                    read += len(data)
                except BlockingIOError:
                    blocked += 1
                    break
                except InterruptedError:
                    interrupted += 1
                    break
                except Exception as error:
                    self._fail("read failure: " + str(error))
                    break
        finally:
            self._stepping = False
        return Progress(self._state, read, written, calls, frames, blocked, interrupted,
                        tuple(events), tuple(rejected), self._error)

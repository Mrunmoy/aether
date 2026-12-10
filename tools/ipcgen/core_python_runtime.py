# Runtime template copied into generated portable Python modules.
from dataclasses import dataclass
import struct
import zlib


class CodecError(ValueError):
    """Rejected schema value, wire envelope, or session operation."""


def _integer(value, bits, signed=False):
    low = -(1 << (bits - 1)) if signed else 0
    high = (1 << (bits - (1 if signed else 0))) - 1
    if type(value) is not int or not low <= value <= high:
        raise CodecError("integer outside encoded range")
    return value


def _encode_value(name, value):
    if name in ("float32", "float64"):
        if type(value) is not float:
            raise CodecError("expected floating-point value")
        try:
            return struct.pack("<f" if name == "float32" else "<d", value)
        except (OverflowError, struct.error) as error:
            raise CodecError("floating-point value outside encoded range") from error
    if name == "bool":
        if type(value) is not bool:
            raise CodecError("expected boolean")
        return bytes([int(value)])
    if name in _SCALARS:
        width, signed = _SCALARS[name]
        return _integer(value, width * 8, signed).to_bytes(width, "little", signed=signed)
    if name in _ENUMS:
        if type(value) is not int or value not in _ENUMS[name]:
            raise CodecError("unknown enum value")
        return value.to_bytes(4, "little")
    return _encode_record(name, value)


def _encode_record(name, value):
    fields, maximum, minimum, identity = _RECORDS[name]
    if type(value) is not dict or set(value) != {f[0] for f in fields}:
        raise CodecError("record fields differ from schema")
    output = bytearray(struct.pack("<HI", SCHEMA_VERSION, identity) if identity is not None else b"")
    for field, kind, fixed, bound in fields:
        item = value[field]
        if kind == "string":
            if type(item) is not str:
                raise CodecError("expected UTF-8 text")
            try:
                encoded = item.encode("utf-8", "strict")
            except UnicodeError as error:
                raise CodecError("invalid UTF-8 text") from error
            if len(encoded) > fixed:
                raise CodecError("UTF-8 byte capacity exceeded")
            output.extend(struct.pack("<H", len(encoded)))
            output.extend(encoded)
        elif fixed is not None or bound is not None:
            if type(item) not in (tuple, list):
                raise CodecError("expected bounded sequence")
            if (fixed is not None and len(item) != fixed) or (bound is not None and len(item) > bound):
                raise CodecError("sequence count outside bound")
            if bound is not None:
                output.extend(struct.pack("<H", len(item)))
            for element in item:
                output.extend(_encode_value(kind, element))
        else:
            output.extend(_encode_value(kind, item))
    if not minimum <= len(output) <= maximum:
        raise CodecError("encoded length outside bound")
    return bytes(output)


def _read(data, position, count):
    if count > len(data) - position:
        raise CodecError("truncated encoding")
    return data[position:position + count], position + count


def _decode_value(name, data, position):
    if name in ("float32", "float64"):
        raw, position = _read(data, position, 4 if name == "float32" else 8)
        return struct.unpack("<f" if name == "float32" else "<d", raw)[0], position
    if name in _SCALARS or name == "bool" or name in _ENUMS:
        width, signed = _SCALARS.get(name, (1 if name == "bool" else 4, False))
        raw, position = _read(data, position, width)
        value = int.from_bytes(raw, "little", signed=signed)
        if name == "bool":
            if value > 1:
                raise CodecError("invalid boolean")
            value = bool(value)
        elif name in _ENUMS and value not in _ENUMS[name]:
            raise CodecError("unknown enum value")
        return value, position
    return _decode_record(name, data, position)


def _decode_record(name, data, position):
    fields, _, _, identity = _RECORDS[name]
    if identity is not None:
        prefix, position = _read(data, position, 6)
        if struct.unpack("<HI", prefix) != (SCHEMA_VERSION, identity):
            raise CodecError("schema version or identity mismatch")
    result = {}
    for field, kind, fixed, bound in fields:
        if kind == "string":
            count, position = _read(data, position, 2)
            count = int.from_bytes(count, "little")
            if count > fixed:
                raise CodecError("UTF-8 byte capacity exceeded")
            raw, position = _read(data, position, count)
            try:
                result[field] = raw.decode("utf-8", "strict")
            except UnicodeError as error:
                raise CodecError("invalid UTF-8 text") from error
            continue
        if bound is not None:
            count, position = _read(data, position, 2)
            count = int.from_bytes(count, "little")
            if count > bound:
                raise CodecError("sequence count outside bound")
        else:
            count = fixed
        if count is None:
            result[field], position = _decode_value(kind, data, position)
        else:
            values = []
            for _ in range(count):
                value, position = _decode_value(kind, data, position)
                values.append(value)
            result[field] = values
    return result, position


def _decode(name, data):
    _, maximum, minimum, _ = _RECORDS[name]
    if not isinstance(data, (bytes, bytearray)):
        raise CodecError("expected encoded bytes")
    if not minimum <= len(data) <= maximum:
        raise CodecError("encoded length outside bound")
    data = bytes(data)
    value, position = _decode_record(name, data, 0)
    if position != len(data):
        raise CodecError("trailing bytes")
    return value


def encode_frame(kind, generation, correlation, contract_id, payload, max_payload=64):
    _integer(kind, 8)
    _integer(generation, 64)
    _integer(correlation, 64)
    _integer(contract_id, 32)
    _integer(max_payload, 32)
    if not isinstance(payload, (bytes, bytearray)):
        raise CodecError("expected payload bytes")
    if kind not in range(1, 6) or generation == 0 or len(payload) > max_payload:
        raise CodecError("invalid envelope metadata or payload bound")
    payload = bytes(payload)
    header = struct.pack("<4sBBHQQII", b"ATHR", 1, kind, 0, generation, correlation, contract_id, len(payload))
    frame = header + payload
    return frame + struct.pack("<I", zlib.crc32(frame))


def decode_frame(frame, max_payload=64):
    _integer(max_payload, 32)
    if not isinstance(frame, (bytes, bytearray)) or len(frame) > max_payload + 36:
        raise CodecError("envelope length outside bound")
    frame = bytes(frame)
    if len(frame) < 36:
        raise CodecError("incomplete envelope")
    magic, version, kind, flags, generation, correlation, contract, size = struct.unpack("<4sBBHQQII", frame[:32])
    if magic != b"ATHR" or version != 1 or kind not in range(1, 6) or flags or not generation:
        raise CodecError("invalid envelope header")
    if size > max_payload or len(frame) != size + 36:
        raise CodecError("envelope length outside bound")
    if zlib.crc32(frame[:-4]) != int.from_bytes(frame[-4:], "little"):
        raise CodecError("integrity failure")
    return kind, generation, correlation, contract, frame[32:-4]


@dataclass(frozen=True)
class Ticket:
    generation: int
    correlation: int
    method: str


@dataclass(frozen=True)
class Completion:
    state: str
    remote_status: int = 0
    value: object = None
    error: str = ""


class Client:
    """Caller-driven hosted client; no I/O, threads or timers. Complete frames only.

    Submit returns (ticket, bytes). Caller owns transmission/failure reporting.
    Terminal entries occupy capacity until collect. Never reuse a session generation
    with stale transport data. Wire CRC is not authentication.
    """
    def __init__(self, generation, capacity=8, max_payload=64):
        _integer(generation, 64)
        _integer(capacity, 32)
        _integer(max_payload, 32)
        if not generation or not capacity or not 16 <= max_payload <= 64:
            raise CodecError("invalid client configuration")
        self.generation = generation
        self.capacity = capacity
        self.max_payload = max_payload
        self._next = 1
        self._pending = {}
        self._negotiation = None
        self._ready = False
        self._stopped = False
        self._tick = 0

    def _identity(self):
        if self._next > (1 << 64) - 1:
            raise CodecError("request identity exhausted")
        identity = self._next
        self._next += 1
        return identity

    def negotiate(self):
        if self._stopped or self._ready or self._negotiation is not None or self._pending:
            raise CodecError("negotiation unavailable")
        identity = self._identity()
        self._negotiation = identity
        offer = struct.pack("<BBHII", 1, 1, 0, self.max_payload, 0)
        return encode_frame(3, self.generation, identity, 0, offer, self.max_payload)

    def _submit(self, method, value, deadline=None):
        if not self._ready or self._stopped:
            raise CodecError("session not available")
        if len(self._pending) >= self.capacity:
            raise CodecError("pending capacity full")
        if deadline is not None:
            _integer(deadline, 64)
            if deadline < self._tick:
                raise CodecError("deadline precedes current tick")
        payload = _encode_record(method + "_request", value)
        if len(payload) > self.max_payload:
            raise CodecError("negotiated payload limit")
        identity = self._identity()
        ticket = Ticket(self.generation, identity, method)
        frame = encode_frame(3, self.generation, identity, SERVICE_ID, payload, self.max_payload)
        self._pending[identity] = [ticket, deadline, Completion("pending")]
        return ticket, frame

    def accept_frame(self, frame):
        kind, generation, correlation, contract, payload = decode_frame(frame, self.max_payload)
        if generation != self.generation:
            raise CodecError("stale generation")
        if kind == 2:
            if not self._ready or self._stopped or correlation or contract not in _NOTIFICATIONS:
                raise CodecError("unexpected notification")
            name = _NOTIFICATIONS[contract]
            return (name, _decode(name + "_notification", payload))
        if kind != 4:
            raise CodecError("expected response or notification")
        if contract == 0:
            if self._negotiation is None or correlation != self._negotiation:
                raise CodecError("unexpected negotiation response")
            if len(payload) != 16:
                raise CodecError("malformed negotiation response")
            status, version, reserved, maximum, tail = struct.unpack("<IB3sII", payload)
            if status or reserved != b"\0\0\0" or tail or version != 1 or not 16 <= maximum <= self.max_payload:
                raise CodecError("negotiation rejected or malformed")
            self.max_payload = maximum
            self._ready = True
            self._negotiation = None
            return "negotiated"
        entry = self._pending.get(correlation)
        if contract != SERVICE_ID or entry is None or entry[2].state != "pending":
            raise CodecError("unknown, duplicate, late or wrong-contract response")
        if len(payload) < 4:
            raise CodecError("missing remote status")
        status = int.from_bytes(payload[:4], "little")
        if status > 0x7fffffff:
            entry[2] = Completion("remote_failure", status)
        else:
            try:
                value = _decode(entry[0].method + "_response", payload[4:])
                entry[2] = Completion("completed", status, value)
            except CodecError as error:
                entry[2] = Completion("malformed", status, error=str(error))
        return entry[0]

    def _entry(self, ticket):
        entry = self._pending.get(ticket.correlation)
        if ticket.generation != self.generation or entry is None or ticket != entry[0]:
            raise CodecError("unknown ticket")
        return entry

    def poll(self, ticket):
        return self._entry(ticket)[2]

    def collect(self, ticket):
        result = self.poll(ticket)
        if result.state != "pending":
            del self._pending[ticket.correlation]
        return result

    def cancel(self, ticket):
        entry = self._entry(ticket)
        if entry[2].state == "pending":
            entry[2] = Completion("cancelled")

    def expire(self, tick):
        _integer(tick, 64)
        if tick < self._tick:
            raise CodecError("tick moved backward")
        self._tick = tick
        for entry in self._pending.values():
            if entry[2].state == "pending" and entry[1] is not None and entry[1] <= tick:
                entry[2] = Completion("timed_out")

    def shutdown(self, state="shutdown"):
        if state not in ("shutdown", "transport_failure"):
            raise CodecError("invalid terminal state")
        self._stopped = True
        self._ready = False
        self._negotiation = None
        for entry in self._pending.values():
            if entry[2].state == "pending":
                entry[2] = Completion(state)

    def _notification(self, name, identity, value):
        if not self._ready or self._stopped:
            raise CodecError("session not available")
        return encode_frame(2, self.generation, 0, identity,
                            _encode_record(name + "_notification", value), self.max_payload)

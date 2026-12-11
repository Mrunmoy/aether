# Caller-driven Python stream client

`StreamClient` connects a generated `core_python` client to synchronous nonblocking
read/write callbacks. It retains one TX frame and one fixed RX buffer (each at
most 100 wire bytes), with no worker, background timer, internal event queue,
implicit reconnect, or descriptor ownership. Python remains a hosted allocating
runtime; these bounds describe retained protocol data, not process memory or
hard real-time execution. Python 3.9 or newer is required.

Generate a contract with `aether-ipcgen.py schema.idl --backend core_python
--service-id 42 --schema-version 3 --outdir generated`. Import its `Client` and use:

```python
import selectors
import time
from tools.aether_stream import FDIO, StreamClient  # source checkout
# Installed import instead: from aether_stream import FDIO, StreamClient

client = generated.Client(generation=77, capacity=8)
io = FDIO(fd)  # already open, configured, nonblocking; caller owns fd
stream = StreamClient(client, io, frame_timeout=2_000_000_000)
now = time.monotonic_ns()
stream.advance(now)
stream.negotiate(deadline=now + 2_000_000_000)
with selectors.DefaultSelector() as selector:
    selector.register(fd, stream.selector_events)
    while stream.state == "active":
        selector.modify(fd, stream.selector_events)
        ready = selector.select(0.01)  # caller owns waiting and deadline scheduling
        mask = ready[0][1] if ready else 0
        progress = stream.step(tick=time.monotonic_ns(),
                               readable=bool(mask & selectors.EVENT_READ),
                               writable=bool(mask & selectors.EVENT_WRITE))
        for event in progress.events:
            if event == "negotiated":
                ticket = stream.submit("copy", {"data": [1, 2]},
                                       deadline=time.monotonic_ns() + 1_000_000_000)
            # Other events are completion Tickets or (notification_name, value).
        for rejection in progress.rejected:
            print(rejection)
        # Poll/collect retained terminal entries, including after stream failure.
        # Decide when to exit; stream.shutdown() does not close fd.
```

This sketch uses the test fixture's `copy` method. Application code must consume
returned events, poll deadlines, collect terminal entries, and define its own exit
condition. `__main__.py` is a complete bounded one-RPC example with these actions.

`submit` and `notify` reject busy TX with `Backpressure` before invoking generated
code, so rejection consumes no request identity. Client pending capacity is
independent from the one-frame TX bound. Calling generated submission methods
directly bypasses this ownership contract. Use `client.poll`, `collect`, `cancel`
through the borrowed client, but let the adapter own frame submission, reception,
expiry and shutdown. All calls are serialized; callbacks must not reenter or
mutate the client, retain views, wait, or hide accepted bytes when raising an error.

`read(capacity)` returns at most that many bytes, `None`/`BlockingIOError` for
would-block, or `b''` for EOF. `write(view)` returns an integer accepted prefix
length, zero/None/would-block, or an exception with no accepted bytes.
`InterruptedError` makes no progress. Each `step` has explicit read/write byte,
frame and callback budgets, and performs at most one write callback. Readiness is
advisory; spurious readiness is safe. Returned events/rejections are bounded by
the frame budget and are caller-owned. No complete next frame is read ahead.

Ticks are caller-defined monotonic integers in 0..2^64-1. Negotiation has an
explicit absolute deadline, and RPC submission accepts an optional absolute
deadline. Optional `frame_timeout` bounds assembly from the first received byte;
its default `None` requires caller-directed abort if a partial frame stalls.
`advance(tick)` applies deadlines without I/O; selector timeouts must ensure it is
called promptly. Expiry and cancellation do not retract an accepted TX frame,
assert remote cancellation, or imply exactly-once remote work.

Malformed framing, CRC mismatch, EOF, callback violations and I/O failures stop
the session, discard TX/RX, and retain pending RPCs as transport failures. CRC is
integrity checking, not authentication. There is no automatic resynchronization.
Complete but semantically rejected frames (wrong generation, late response,
unknown correlation) are returned in `rejected`; pending work remains governed by
its deadline. Earlier completed/timeout/cancel results survive later failure.
`abort(reason)` reports caller-known failure; `shutdown()` retires pending work as
shutdown. Neither closes the borrowed descriptor. Reconnect requires a stopped
session, a fresh generated client, a new transport object and a different nonzero
generation; the caller must avoid reuse of *any* generation whose frames could
remain in the system. Old results remain collectable on the old client. Reconnect
never drains or repairs an old descriptor: supply an actual fresh transport.

## CLI and standalone installation

The CLI operates one RPC after negotiation on an **explicit inherited** descriptor.
It does not discover/open/configure a device or create a connection:

```sh
python3 -m tools.aether_stream --module generated/echo_core.py --fd 3 \
  --generation 77 --method copy --request '{"data":[1,2]}' --timeout-ms 5000
cmake -S tools/aether_stream -B /tmp/aether-stream-build \
  -DCMAKE_INSTALL_PREFIX=/tmp/aether-stream-sdk
cmake --install /tmp/aether-stream-build
python3 /tmp/aether-stream-sdk/bin/aether-stream.py --help
```

The launching application must inherit an already nonblocking fd (for Python
`subprocess`, use `pass_fds`). Generated module paths are trusted executable
Python. The CLI emits terminal completion JSON; exit zero means protocol
completion, even when application `remote_status` is nonzero. Framework/transport
failures exit nonzero. The timeout bounds the whole exchange, not each phase.
Installed imports use `PYTHONPATH=<prefix>/share/aether-stream/python`. The release packaging command selects this independent SDK with
`AETHER_PACKAGE_SDKS=python`; it is separate from the IDL generator archive.

## Qualification

Run `PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/aether_stream/tests -q`.
Tests generate the actual C99/Python contract, compile public C99 lite handlers
with strict warnings, and run fragmented socketpair and raw PTY exchanges plus a
CLI exchange. They validate negotiation, two pending requests, backpressure,
notifications, bounds, stale/late responses, timeout, cancellation, EOF, malformed
frames, callback violations and explicit reconnect. The service test executable
uses blocking host I/O deliberately; the Python adapter does not.

To qualify against extracted SDKs, set `AETHER_STREAM_IPCGEN` to the installed
`bin/aether-ipcgen.py` and `AETHER_STREAM_SDK_PREFIX` to the extracted C99 lite
prefix before running the same tests. Set `AETHER_STREAM_PACKAGE_PREFIX` to the
extracted Python stream prefix to exercise its installed module and CLI too. Linux fd/socketpair/PTY behavior is exercised;
no native Windows/macOS serial, physical UART, cross-process hard-real-time or
hardware throughput qualification is implied. Other platforms may supply their
own nonblocking callbacks, subject to the same contract.

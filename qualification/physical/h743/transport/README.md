# Separate H743 binary UART qualification

This fixture links the actual production C99 `aether::lite_core` and shared wire
codec. Its caller-owned context, generated Echo C99 dispatch and Python bindings
come from `echo.idl` (service 42, schema 3, generation 77). It is a separate firmware
image from the text/checkpoint mixed workload. It does not introduce a runtime
thread, driver, queue or OS dependency. UART route/board connection must be approved
and recorded by the hardware owner; this directory performs no device discovery.

The platform `uart` target links `aether_h743_uart_service` and `transport.cpp`.
That main owns a real 1 kHz SysTick for the common HSI64 board profile. It polls the
board's one-byte nonblocking read/write hooks. Each progress call performs at most
16 byte I/O attempts, retains the production TX view across would-block, and only
consumes a byte after the driver accepts it. No UART ISR/ring, DMA or USB driver is
used. Busy polling is intentional: a 1 ms sleep can overrun the hardware receive
register at 115200 baud. The host uses stop-and-wait exchanges, not unrestricted
pipelining; no flow-control or full-duplex saturation claim is made.

The service requires version negotiation before application dispatch. Copy returns
application status 7 and the identical bounded 0..8-byte payload. Note is echoed
as a generated notification before further input is accepted. One pending notice
belongs to the fixture and is retained until it can be queued; there is no
unbounded application queue. Stats and Finish use generated typed responses.
Finish stops input only after its accepted response drains, then the platform
writes the distinct ASCII `AETHER H743 TERMINAL PASS` record. Binary parsing stops
before that record. Failure diagnostics can terminate the binary session.

A 250 ms idle gap after any input activity explicitly resets RX through the public
runtime API. This also resets after a fully consumed frame; the reset counter does
not prove that each reset discarded a partial frame. The driver intentionally
transmits a 20-byte incomplete envelope, waits 400 ms, and requires the following
valid RPC to succeed without executing the incomplete request. CRC damage is a
separate ordinary rejection/recovery probe. Reset preserves queued TX and the
negotiated session. The service has a finite 60-second lifetime; reconnecting a new
client requires resetting/restarting the fixture. This is qualification policy,
not a change to production timeout or generation semantics.

The independent host driver uses generated Python envelope/typed codecs and client
correlation. It writes chunks of 1/2/3/5/8 bytes, reads at most 7 bytes per call,
validates status and payload, and checks exact handler, echoed-notification and
RX/TX byte totals. The nine generated counter fields are, in order: Copy calls,
Note callbacks, queued echoed notes, accepted RX bytes, accepted TX bytes, parser
rejections, idle RX resets, elapsed milliseconds, and TX would-block observations.
The Finish snapshot includes all bytes of its request and excludes its own response;
the driver checks that boundary exactly. Rejection/reset counts are lower bounds
because parser resynchronization and additional scheduling gaps can add events.

## Host validation

```sh
cmake -S qualification/physical/h743/transport -B /tmp/aether-h743-uart-host -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-h743-uart-host -j2
ctest --test-dir /tmp/aether-h743-uart-host --output-on-failure
```

This is a standalone **C-only** build. The host executable uses nonblocking pipes
and deliberately refuses every fifth write attempt to qualify stable partial TX
and handler-once behavior. It uses the same fixture engine as the firmware. Pipe
results are labeled `host_pipe_functional`; their timings are not physical UART
or MCU performance evidence.

## Owner-operated physical run

After flashing the exact UART ELF and establishing the documented UART route:

```sh
python3 qualification/physical/h743/transport/driver.py \
  --device /dev/OPERATOR_APPROVED_UART \
  --firmware /absolute/path/to/aether_h743 \
  --generated /absolute/path/to/transport/generated/echo_core.py \
  --samples 128 --output /absolute/path/to/physical-uart-result.json
```

The port is configured 115200, 8N1, raw, without hardware flow control; settings
are restored on exit. The driver explicitly asserts DTR with `TIOCMBIS` and checks
`TIOCMGET`; unsupported or unasserted modem control is an error. This is required
for the allocated Raspberry Pi Debugprobe CDC route. It claims exclusive tty
access and, for the exact allocated `...E660C0D1C78B2E32-if01` by-id path, holds the
same `/tmp/aether-E660C0D1C78B2E32.lock` used by the hardware owner. Explicit generic
ports remain supported, without locking that allocated probe. The owner must finish
and release the flash/OpenOCD lock before invoking this driver; do not run it while
`run_board.py` owns the serial port. No additional flashing helper is needed.
Before negotiation, stale input is flushed once; afterwards any non-envelope prefix
is rejected, never silently skipped. The service must be the binary UART image and
must not emit unsolicited startup text. DTR/lock observations are recorded in JSON. Start within the firmware's 60-second lifetime. The script
never flashes/resets a board or chooses a port. An ELF hash records the supplied
file, not proof that it was flashed: retain root's flash/probe/board/route and source
manifest separately. Generation 77 is fixed for this one finite qualification
session; it is not authentication or a reconnect policy.

Raw RTT samples begin before the first fragmented request write and end after
complete generated response validation. They include Python/OS scheduling,
UART serialization, service execution and decoding. Nearest-rank p50/p95/p99/max
are host-observed **stop-and-wait RTT**, not one-way or CPU-cycle latency. The
throughput interval includes sampled RPCs and interleaved notification exchanges;
RPC application bytes/s counts only the 8-byte request plus 8-byte response payloads,
while wire bytes/s includes all measured RPC/notification envelope bytes. Neither
is saturation throughput or a comparison with another library. Hashes cover the
host driver, generated client, and supplied executable; raw samples and exact
counters are retained in JSON. No physical results are claimed by this source.

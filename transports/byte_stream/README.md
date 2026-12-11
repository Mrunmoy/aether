# Bounded caller-driven byte transport

`aether::byte_stream` provides a pump that moves bytes between a serialized endpoint and injected
nonblocking read/write callbacks. It owns no file descriptor, driver, allocator,
message queue, clock, thread or scheduler. `rpc_byte_endpoint` adapts the core
stream RPC/notification bridge; a C99 runtime adapter appears in the PTY fixture.

The caller owns exclusive RX scratch and both contexts. Scratch must not alias
endpoint storage. Each progress call makes at most one write and one read, capped
by `read_bytes`, `write_bytes`, `frames` and `io_calls`. It first attempts TX,
then feeds buffered RX (including empty input to retry a ready notification), then
may read into empty scratch. A partial endpoint consumption retains the raw byte
suffix; no further read overwrites it. This is a bounded byte buffer, not an
additional complete-message queue. Endpoint callbacks must respect supplied frame
budgets; I/O callbacks must not block or retain views.

Only actual successful write counts advance TX. Would-block and interrupted
callbacks report zero bytes, are counted, and are never retried within the same
call. Positive `ok` counts must not exceed the offered span. EOF, I/O failure or
endpoint contract failure is returned to the caller with partial progress counts;
the caller owns abort/reconnect policy. No implicit session restart occurs.
A closed/failing result does not automatically discard accepted bytes or latch
shutdown; stop driving that session before coordinating its shutdown.

`reset_rx()` is an explicit caller decision after input/device access is quiescent.
It resets endpoint RX and scratch, preserving accepted TX and pending RPC. It does
not flush a device or restart an operation. Interrupted syscalls normally require
no reset: subsequent calls resume the same suffix. Actual link loss may instead
require permanent bridge abort and a new session generation.

## Build and validation

```sh
cmake -S transports/byte_stream -B /tmp/aether-byte-stream \
  -DAETHER_SOURCE_ROOT="$PWD" -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/aether-byte-stream -j2
ctest --test-dir /tmp/aether-byte-stream --output-on-failure
```

An enclosing build can supply core/lite targets, or an installed consumer can use
`find_package(aether_byte_stream 0.1 CONFIG REQUIRED)` and link `aether::byte_stream`.
The library uses portable C++20; the host PTY fixture is Linux-only and requires
permission to open a pseudo terminal. No hardware or dependencies are modified.

The pump unit test checks interrupted/would-block writes, partial TX, raw RX suffix
retention, budgets, reset and invalid configuration. The native fixture forks a
real child process running the pure-C99 portable service over a raw nonblocking
POSIX PTY. Reads are capped at five bytes and writes at three bytes; predictable
callback returns inject EINTR-style interruptions. Both directions first receive
an incomplete envelope and explicitly reset RX before recovery. Then 100 RPCs
interleave with 100 64-byte notifications in each direction. Inbound notification
backpressure retains the frame until the application releases capacity; accepted
notifications and server handlers execute once per operation. RPC status/payload,
notifications, syscall budgets and child exit are checked. These injected
interruptions are not a claim of physical USB disconnect testing. Thirty-second
progress deadlines, process alarms and a 45-second CTest timeout bound the fixture.

Development validation on Linux x86_64 passed the 11-test core/protocol suite,
both standalone pump/PTY tests with GCC 11.4, both with Clang 20.1 ASan/UBSan,
and an installed-package consumer test. `evidence/development-*` preserves logs
and tested binary hashes; these are unpinned development observations. The PTY
fixture completed in about eleven seconds and is not an endurance result.

## Linux serial device adapter

`serial_device.hpp` is installed on Linux only. `serial_device::open(path, baud)`
opens the explicitly selected device nonblocking and close-on-exec, configures raw
8N1 without software/hardware flow control, and returns zero or an errno value.
Supported baud rates are 9600, 19200, 38400, 57600, 115200 and 230400. Other rates
fail before opening the path. The object owns one descriptor; `io()` supplies
nonowning callbacks to the existing pump. `native_handle()` lets the caller use
poll/epoll and explicit deadlines without a receiver thread or timer queue.

Each callback makes at most one syscall. Interrupted/would-block operations return
to the caller. No data is flushed, DTR/RTS explicitly toggled, prior termios state
restored, or reconnect attempted. Linux driver errors and EOF are reported; the
application decides whether a session is permanently lost and coordinates parser,
RPC and ownership shutdown before closing. Stop all pumps and native-handle users
before close/destruction. USB CDC devices using a tty interface can use this
adapter; enumeration, permission management and physical USB behavior are outside
its contract. No physical device was opened in qualification.

The Linux PTY test verifies raw binary control bytes in both directions, baud and
termios settings, nonblocking/close-on-exec flags, empty reads, bounded return on
saturation, repeated close, reopen, disconnect and non-tty rejection. It adds no
application queue or copy: reads and writes use the caller's spans directly.
Kernel tty buffering remains part of the device path and is not claimed absent.

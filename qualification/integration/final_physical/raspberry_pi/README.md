# Physical Raspberry Pi integration

> Historical reproduction fixture: original package versions and accommodations
> remain intentionally unchanged. Use the current corrected-package fixture at
> `qualification/integration/current/` for new integration verification.


This fixture consumes the published Aether 0.1.0, Aeolus 0.1.1, and Ouroboros
2.0.0 implementations. It adds no dependency to Aether itself and changes no
dependency repository or published source. Aether and Aeolus are rebuilt natively
from checksum-verified published source archives because the published Linux
archives are x86-64. Ouroboros is header-only.

Verified physical hosts through existing SSH configuration:

- `pi2b` / `pi-2b-01.local`: Raspberry Pi 2 Model B Rev 1.1, `armv7l`, 32-bit
  Raspbian 13.4 armhf, GCC 14.2.0.
- `pi3b` / `pi3b-plus-01.local`: Raspberry Pi 3 Model B Plus Rev 1.4, `aarch64`,
  64-bit Debian 13.7 arm64, GCC 14.2.0.

Pi wall clocks lag archive timestamps; initial Make builds emitted clock-skew
warnings. All qualification durations use monotonic clocks. No clock or system
package configuration was changed. Pi2 CMake 3.31.6 was privately extracted under
`/tmp/aether-final-physical/tooling`, with libjsoncpp26 and librhash1, from its apt
repository using apt-provided SHA256 checksums. Its outbound DNS failed, so Ubuntu
downloaded and transferred the packages automatically. No manual source transfers
or apt system installation were used.

## Reproduction

`deploy.py --host pi2b --aether ARCHIVE --aeolus ARCHIVE --ouroboros ARCHIVE`
verifies fixed published archive hashes, transfers archives and fixtures using
SSH/SCP, then runs `prepare.sh`. Repeat for `pi3b`. CMake >=3.20 must already be
available in PATH or in the documented private tooling directory. Sources are
extracted into private directories; no live dependency checkout is consumed.
`prepare.sh` runs 24 native Aether tests, installs Aether/Aeolus, runs the existing
two-process baseline and Aeolus fixtures, runs the installed Aether IPC consumer,
and builds the distributed fixture. Aeolus's own test suite is not claimed by this
command; its actual library is used in the integration workloads.

The generated files are reproducible from the published Aether source:

```sh
python3 -m tools.ipcgen tools/aether_stream/tests/fixtures/echo.idl --outdir GENERATED --backend core_c --service-id 42 --schema-version 3
python3 -m tools.ipcgen tools/aether_stream/tests/fixtures/echo.idl --outdir GENERATED --backend core_python --service-id 42 --schema-version 3
clang-format --version  # Required formatter: 23.1.0
clang-format --style=file:.clang-format -i GENERATED/echo_core.c GENERATED/echo_core.h
```

The generated C/header files receive this explicit post-generation formatting
step with clang-format 23.1.0. Campaign source and binary hashes identify the
original frozen inputs; subsequent formatting is validated in separate finite
build directories and does not replace those historical artifacts.

`distributed.py --host pi2b --root WORKDIR --seconds 10 --output NEW_OUTPUT`
runs the finite workload. WORKDIR contains `published/` (the checksum-verified
Aether source), `generated/`, and `fixture/`. `verify.py NEW_OUTPUT` independently
checks terminal conservation, checkpoint monotonicity, remote counters, allocation
audit, and requested elapsed duration. `--seconds 29700` is the frozen endurance
configuration, allowing more than eight hours of concurrent overlap. No duration
is inferred from launch or an unfinished checkpoint. The remote service path is
`/tmp/aether-final-physical/build/distributed/distributed_service`.

Each request traverses generated Python/C99 framing over an application-provided
SSH stdio byte stream. The Pi handler uses Ouroboros capacity-one write/read
reservations and an actual bounded Aeolus source dispatch. Every request cancels
an unpublished reservation, publishes one packet, rejects a full-ring push,
dispatches exactly once, and reclaims exactly once. Clients deterministically
exercise cancellation, deadline expiry, late responses, one-frame TX backpressure,
and typed notifications. No automatic retry hides terminal accounting.

The existing two-process fixture separately exercises native Linux shared memory,
async RPC, Aeolus epoll watches/timers, bounded lane pressure and fd restoration.
The distributed fixture is synchronous at its C99 handler boundary. It is not
an ISR test, an MCU DMA test, independent subscriber broadcast test, or a claim
that SSH is a native Aether network transport.

## Distributed physical paths

`pi_relay.py --client pi2b --server pi3b --output NEW_OUTPUT` connects two existing
SSH sessions through an Ubuntu byte relay. The Pi client uses `pi_client.py`,
`driver.py`'s generic Link class, and generated `echo_core.py` staged in
`/tmp/aether-final-physical/pi-client/`. It verifies 32 RPCs and eight typed
notifications, with exact request/response bytes and remote queue conservation.

`usb_relay.py --host pi2b --device EXPLICIT_CDC --output NEW_OUTPUT` relays a Pi
client over SSH to H743-A native USB. Stage `mcu_client.py`, the USB workstream's
`driver.py` and generated `mcu_echo_core.py` under the remote `mcu-client/`
directory. Both Pis passed separately while owning the native endpoint
exclusively. These are Pi -> SSH -> Ubuntu -> USB -> MCU paths. They are not
direct physical Pi-to-MCU or MCU-to-MCU links. Obtain the USB workstream's
exclusive endpoint handoff before rerunning. The relay closes/restores the
serial endpoint before handing it back.

## Measurements and limits

Manifests retain OS identity, binary/archive/source hashes and exact release
identities. Checkpoints retain terminal counts, cumulative bytes, bounded log2
microsecond RTT histograms, Ubuntu CPU and memory observations. Remote checkpoints
retain process user/system CPU, peak RSS, monotonic time, pipeline size and
allocation audit counts. SSH/OS scheduling contributes to these measurements;
they are not library CPU latency or isolated benchmarks.

The allocation audit covers direct linked malloc/calloc/realloc calls and ordinary
C++ new/new[] while the reservation/dispatch path runs. It excludes initialization,
SSH, kernel allocations, Python, aligned allocation APIs and calls hidden inside
shared runtime libraries. A zero count is only this scoped hot-path result.
Native Linux stack high-water marks and process-wide allocation freedom are not
established. The fixture's software reservation cancellation is not DMA device
quiescence. USB DMA qualification belongs to the separate H743-A workstream.

## Published package portability findings

1. Ouroboros's header-only v2.0.0 `ouroborosConfigVersion.cmake` contains an
   unconditional 64-bit pointer-size suitability check (lines retained in
   `packaging-evidence/`). `find_package(ouroboros 2 CONFIG REQUIRED)` rejects the
   actual 32-bit Pi even though the published headers compile and run there.
   The consumer's ARM32 branch directly imports the checksum-verified public
   headers and asserts `version::k_packed == 0x020000`. This is not successful
   ARM32 CMake package discovery. ARM64 uses the original exact-version package.
2. Aeolus v0.1.1 Linux epoll's 64-bit atomic error counters require `libatomic`
   on this ARM32 toolchain. Its exported static target does not add that link
   dependency. The original failure includes unresolved `__atomic_fetch_add_8`;
   the qualification consumer adds `atomic` explicitly. The dependency stays
   unchanged. This is a package/toolchain integration accommodation, not proof
   of a runtime accounting defect.
3. Aether's historical integration fixture intentionally requests version 2 of
   the earlier candidate SDK it qualified. This is a historical fixture pin,
   not an unconditional defect in current package metadata. `prepare.sh` copies
   that workload and changes its package requirement to published release 0.1.0
   only in the separate qualification application. The old archive-pinned runner
   remains historical evidence and is not used to qualify the new packages.

Failed initial builds are retained alongside passing results. These packaging
findings are separate from the two earlier Aeolus owner-review runtime concerns.

## Additional physical paths to H743-B

Both Pis also passed NEW finite sessions through Ubuntu to H743-B's probe UART.
These supplement the Aether-only UART path; they do not replace or extend the
three-library combined B image and do not repeat standalone endurance.

`b_uart_build.py --aether ARCHIVE --repository AETHER_REPO --output NEW_BUILD`
extracts the checksum-verified published Aether 0.1.0 source and overlays only
`qualification/physical/h743` from preserved commit
`5d088f0b209bfe5c07553dc39d5cf7496f691f5a`. No core code changes or kernel are used.
The fresh ELF is byte-identical to the earlier independently qualified UART ELF:
`e6641a4f320214f9efa5e1c193afa797b2944f2a470a0c0d89dfc16f804bc931`.
The build manifest separately records package/fixture archive hashes, exact
revisions, generated files, toolchain commands, ELF/map hashes and the absence
of kernel dependencies. Retained build observations are in `evidence/b-uart-build`.

Stage `b_uart_client.py`, the build's preserved `transport/driver.py`, and its
`firmware/transport/generated/echo_core.py` under each Pi's
`/tmp/aether-final-physical/b-uart-client/` through SSH/SCP. After an explicit
exclusive B handoff, run:

```sh
python3 b_uart_relay.py --host pi2b --build NEW_BUILD --output NEW_CAPTURE
python3 verify_b_uart.py NEW_CAPTURE
```

Repeat with `pi3b` and another output directory. The relay pins probe
`E660C0D1C78B2E32`, checks silicon UID before programming, holds the shared probe
lock across flashing and serial use, explicitly configures 115200 baud and DTR,
and records both raw byte directions. Each session uses the same unchanged
qualified protocol/driver, including CRC rejection and partial-frame idle reset.
Firmware halts after Finish, so each finite session programs/resets the same
verified image. All handles close before ownership returns for the combined run.

Both captures and independent verifications passed: 35 total Copy handlers
(32 measurement samples plus three preflight calls), eight typed notifications,
2,367 transmitted bytes and 2,557 received bytes per Pi. The verifier reconciles
raw stream hashes/lengths, client/device counters, generated-driver hashes and
firmware/build identity. `evidence/pi2b-h743-b` and `evidence/pi3b-h743-b` retain
these new results. The topology is Pi -> SSH stdio -> Ubuntu -> probe UART ->
H743-B, explicitly host-mediated, with no claimed direct physical Pi/MCU link.

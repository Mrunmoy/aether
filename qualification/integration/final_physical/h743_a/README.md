# H743-A native USB and DMA qualification

This optional fixture links published Aether v0.1.0 C99 lite/wire implementation
and generated C99/Python Echo bindings with published Ouroboros v2.0.0. It runs
on the allocated STM32H743-A, probe `1029`, UID
`00170035-3033510E-31373838`. It does not add a mandatory dependency to Aether.
The original standalone H743 qualification at `5d088f0` is unchanged.

Zephyr `4c6971ba90a3231092758d876d03f8d73b41554e` supplies its actual USB2 FS
device controller and legacy CDC ACM stack. The deprecation warning is retained.
PA11/PA12 are native USB pins; PA9/PA10 USART1 carries separate evidence logs.
Native USB is not the debug probe's UART bridge. No other board is discovered or
opened. The host endpoint is selected by its UID-derived descriptor:
`usb-Aether_Aether_H743-A_Qualification_383033510E00170035-if00`.

Every Copy RPC uses two physical DMA1 memory-to-memory transfers: staging into
an externally owned Ouroboros write reservation, then externally owned read
reservation into a sink. The firmware requires AXI SRAM reachability, 32-byte
alignment and D-cache enabled. Caller-supplied clean/invalidate hooks implement
cache ownership. Each payload is a complete isolated cache line. Guard lines
are initially cleaned and invalidated before every comparison, so comparisons
observe memory rather than a stale cached sentinel. Partial-line invalidation
is rejected. Software reservation cancellation and rejection of cancellation
while device-owned are checked for every request. Complete/reclaim happens only
after transfer-complete and hardware EN clear; failures leave reservations
pinned and cause the workload to fail. There is no claim of forcibly revoking
an active bus master. DMA setup follows the published Ouroboros hardware fixture.

The fixture extends the earlier qualification service, not production Aether.
Its finite lifetime is ten hours. Finish returns exact handler/notification/wire
counters, emits a terminal, then resets the service for another session. DMA
counters are cumulative since boot. A verifier run therefore expects one session
per freshly flashed final image. Note value `0xa743` requests a fixture-only
100 ms delayed USB soft disconnect, followed by a one-second disabled interval
and re-enable. The host sends a partial envelope, observes native disappearance
and re-enumeration, and verifies same-session recovery. This is real controller
interruption, not manual cable removal, hub-power removal or MCU-to-MCU wiring.

The host uses bounded one-at-a-time RPC traffic and a capacity-eight generated
client. It validates every payload and correlation, publishes one typed note per
four requests, checks exact Stats counters each minute and at Finish, and writes
one little-endian uint64 nanosecond RTT sample per Copy. Percentile summaries use
1 microsecond histogram upper bounds, with an explicit overflow bucket; raw
samples remain available for independent exact recomputation. No eight-hour
completion is claimed merely by building or launching the commands.

The busy-polling firmware intentionally remains runnable. Zephyr idle-hook CPU
load is recorded in per mille, along with main-stack sentinel free space and
zero dynamic allocation wrapper calls. These are measured observations, not
worst-case guarantees. The wrappers cover libc allocation/free and Zephyr
k_malloc/calloc/realloc/free; zero kernel heap is configured. Newlib still has
an available arena, whose size is represented in the retained map. The host
records current `/proc/self/status` RSS separately from inherited process
high-water RSS, which can include the tool launcher's earlier memory usage.

## Frozen build

`build.py` exports this fixture from a committed revision, checks published
package hashes, and verifies every existing kernel input against its retained
archive before building. Aether is rebuilt from the exact published source
to match the Zephyr GCC15.3 softfp build configuration. The published M7 SDK
records GCC13.2.1, soft float and Generic system configuration; this fixture
does not claim to have demonstrated a link failure with that archive.
The manifest retains exact versions, input hashes, commands, compiler, map,
configuration and final ELF hash. Dependency repositories are not modified.

```sh
python3 qualification/integration/final_physical/h743_a/build.py \
  --revision "$FIXTURE_COMMIT" --out /tmp/aether-a-frozen \
  --aether-package /tmp/aether-v0.1.0-publication/downloads/aether-source-v0.1.0-9f37b5f2a7fd.tar.gz \
  --aether-checksums /tmp/aether-v0.1.0-publication/downloads/SHA256SUMS \
  --ouroboros-package /tmp/ouroboros-v2-verify/ouroboros-v2.0.0.tar.gz \
  --ouroboros-checksums /tmp/ouroboros-v2-verify/ouroboros-v2.0.0.tar.gz.sha256 \
  --kernel-dir /tmp/aether-h743-kernels \
  --kernel-manifest /tmp/aether-h743-zephyr-dev15/manifest.json
```

Run a final finite session after flashing the frozen image. `flash_capture.py`
holds `/tmp/aether-1029.lock`, enforces silicon UID before programming, verifies
flash and captures durable UART evidence. `driver.py` separately holds the
native endpoint lock. Start the driver only after `AETHER_NATIVE_USB_READY`.
No flash, halt or reset may occur during a campaign.

```sh
python3 flash_capture.py --firmware /tmp/aether-a-frozen/build/zephyr/zephyr.elf \
  --build-manifest /tmp/aether-a-frozen/manifest.json \
  --out /tmp/aether-a-capture --seconds 29900 --stop-on-terminal
python3 driver.py --generated /tmp/aether-a-frozen/build/service/generated/echo_core.py \
  --firmware /tmp/aether-a-frozen/build/zephyr/zephyr.elf \
  --out /tmp/aether-a-endurance --seconds 29700 --recovery --recover-every 3600
python3 verify.py --capture /tmp/aether-a-capture --host /tmp/aether-a-endurance \
  --minimum-seconds 28800 --output /tmp/aether-a-verification.json
```

The first two commands are concurrent supervised processes. For finite validation,
use `--samples 128 --recovery` instead of `--seconds`, and a 120-second capture.
The independent verifier checks flashed/built/host ELF identity, firmware terminal
and DMA arithmetic, observed cache profile, stack/CPU checkpoints and raw latency
inventory. Preserve all unsuccessful attempt directories. Exact terminal RPC
cancellation/expiry belongs to the separate combined three-library H743-B workload;
this transport workload reports zero such terminal outcomes explicitly.

For automated concurrent launch, `run_lane.py` performs that entire sequence,
waits for readiness and native enumeration, and stops its children on failure:

```sh
python3 run_lane.py --build-dir /tmp/aether-a-frozen --out /tmp/aether-a-campaign \
  --seconds 29700 --recover-every 3600 --minimum-seconds 28800
```

It retains a separate manifest of the host supervision scripts, because their
revision may be later than the frozen firmware revision without changing the
built image. `--seconds 65 --recover-every 10 --minimum-seconds 60` is the short
endurance-driver preflight, not an eight-hour campaign.

The frozen finite preflight and compact source/evidence hashes are recorded in
[evidence/RESULT.md](evidence/RESULT.md). Its raw logs remain under the explicitly
recorded `/tmp/aether-final-a/final-preflight/` directory.

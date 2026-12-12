# H743-A frozen physical preflight

PASS: one uninterrupted 65.006232478-second host interval with six intentional
native USB soft-disconnect/re-enumeration recoveries. This is a finite preflight,
not eight-hour integration endurance.

Firmware was built from fixture commit
`9c159d6ed51e5e154d125df912225d64f28d858c`, ELF SHA-256
`20e9a1a39716341dbb7b3ce365c38f67143cf24060cd322333ac5ff5f429f7cd`.
The actual published Aether source package is v0.1.0 at
`9f37b5f2a7fd3259cec2881eaed15ce9d5be3a16`; Ouroboros headers are the verified
v2.0.0 package. Build and package hashes are in `build-manifest.json`.
The host-supervision revision is separately identified by script hashes in
`lane-manifest.json`; subsequent host cleanup hardening does not alter this ELF.

| Observation | Result |
|---|---:|
| Requests / successful responses | 11,980 / 11,980 |
| Actual DMA1 transfers | 23,960 |
| Software reservation cancellations | 11,980 |
| Device-owned cancellation rejections | 23,960 |
| Reclaimed read reservations | 11,980 |
| Final free ring slots | 2 of 2 |
| Adjacent memory sentinel checks | PASS |
| Main stack free sentinel bytes | 7,276 of 8,192 |
| CPU idle-hook sample | 906 per mille non-idle |
| Wrapped libc/Zephyr allocation calls | 0 |
| Host sampled peak resident memory | 19,444 KiB |
| Copy throughput including recovery | 184.290 requests/s |
| USB interruption/reopen observations | See six exact observations in verification.json |

CPU sampling includes deliberate one-second disabled intervals and the fixture's
busy polling. Stack values are observed sentinels, not guaranteed maxima. The
linked image reports text 48,708 bytes, data 635 and bss 19,798; these are linker
categories, not an exhaustive sum of all available/reserved memory. The retained
map includes Newlib's available arena and kernel storage.

`verification.json` was independently computed from the host result, firmware
UART counters, exact flashed ELF and latency sample inventory. Host request,
response, publication and wire-byte arithmetic matches every periodic/final
Stats response. Firmware independently matches requests, two DMA transfers per
request, one reservation cancellation/reclaim and two device-owned rejections.
The first 28 UART lines predated the new boot and were retained but excluded.

Full evidence is retained at `/tmp/aether-final-a/final-preflight/`; frozen build,
source archive, maps, symbols and tool/configuration records are at
`/tmp/aether-final-a/frozen-9c159d6/`. `retention.json` hashes both compact copies
and externally retained raw evidence. This directory is a compact report, not a
standalone raw-evidence bundle. No dependency repository was modified.

The initial 2 MiB H743-A flash image was backed up before programming, SHA-256
`a73e02566561a9baa7db38705823f607f1758b61b21453a7d0db8185bbca3437`.
An unsuccessful 1 MHz probe-connection attempt is retained at
`/tmp/aether-final-a/usb-run-02/flash.log`: target examination failed before
programming. The established 100 kHz connect-under-reset sequence succeeded;
programming then uses 1 MHz after UID verification. Preliminary candidate runs
are retained separately. The first candidate inherited a `physical_uart` output
label even though its explicit endpoint was native USB; the final driver labels
the scope correctly as `physical_native_usb_dma`.

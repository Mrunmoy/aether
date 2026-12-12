# Physical STM32H743 qualification

These qualification fixtures use unchanged production Aether. They do not extend
the standalone v0.1.0 feature scope or authorize another release. Host ecosystem
integration is independently recorded in `../../integration/published/evidence/RESULT.md`.

Only CMSIS-DAP serial `E660C0D1C78B2E32` is allocated. Host tools additionally check
silicon UID words `00340017 3033510a 31373838` before programming. Observed CPUID
is `411fc271`, DBGMCU ID `20036450`, with 2048 KiB flash. The fixture uses the
H743IIT6 memory map; package identification is not inferred solely from registers.
No other probe or target may be opened. Existing flash was backed up first;
SD storage is not used.

Read `platforms/README.md` for pinned kernels, clocks, caches, static storage,
ISR contracts and build commands; `workload/README.md` for accounting and
measurement definitions; and `transport/README.md` for generated C99/Python UART.

## Acceptance sequence

Freeze a complete source commit and use `platforms/build.py --revision COMMIT`.
Retain source/dependency archives and hashes, compiler/configuration, ELF/HEX/maps
and build manifest. A development build is not final acceptance. Enforce identity:

```sh
python3 qualification/physical/h743/host/run_board.py \
  --firmware /absolute/build/firmware/aether_h743 \
  --build-manifest /absolute/build/manifest.json \
  --seconds 10 --cache-state 0 --timeout 40 \
  --output /absolute/new-private-run
```

Execute baremetal, actual FreeRTOS, ThreadX and Zephyr with cache off and on.
The binary UART fixture uses `host/run_uart.py`, which releases its flash lock
before the independent generated-Python driver acquires the same probe lock.
DTR must be asserted: Raspberry Pi Debugprobe CDC firmware uses that signal to
activate UART forwarding. This is not target reset or hardware flow control.

For endurance use one frozen build with 29,700 nominal seconds and host arguments
`--minimum-wall-seconds 28800 --timeout 29820`. START and STOP markers bound the
host monotonic workload interval, excluding initial benchmarks and final bulk
reporting. Require at least 28,802 observed seconds, including two seconds of
receive-timestamp margin, plus complete accounting, sample inventories, expected
cache/revision/platform and successful terminal. HSI-derived ticks alone do not
prove eight wall-clock hours. Short or interrupted runs cannot be summed.

Raw UART bytes and timestamped lines are flushed as received and fsynced after
each burst reaches a 100 ms idle read, avoiding disk-sync stalls in the receive
path. Both logs are also fsynced before terminal results are saved. Firmware checkpoints
recur every ten seconds; host capture checkpoints every minute. Retain flash
verification, binary, source snapshot, frozen verifier, terminal results and hashes.
Do not halt, reset or reflash during endurance. Preserve private raw evidence
outside public source/release packages; publish reviewed results only if authorized.

`host/read_diagnostic.py` halts the allocated core to save its DTCM mirror. It is
finite-run diagnostics, not a UART substitute, and must not interrupt endurance.
A mirror is complete only if its byte total does not exceed capacity.
`host/audit_elf.py` retains section/symbol inventories; absent allocation symbols
alone do not exclude custom allocators.

## Scope boundaries

Core calls and payload accesses are caller-serialized. ISR paths use documented
native readiness. Kernel idle/timer machinery is separate from Aether: no Aether
receiver thread, hidden payload queue, allocator or mandatory executor is added.
CPU tick sampling estimates preempted-context residency, not precise cycle usage.
Same-task native comparisons are not cross-task one-way latency measurements.

Cache-on covers ordinary single-core SRAM, not DMA, cross-core coherency or MPU
isolation. UART uses polling at 115200 baud and bounded stop-and-wait host traffic,
not saturation throughput or flow control. No target USB-controller/device-stack
path is supplied. Physical target USB remains unqualified; the probe's USB-to-UART
connection is not target USB qualification.

Development failures and source mismatches remain separate from frozen acceptance.
Neither these sources nor compilation establish physical results. The final report
records actual matrix/endurance outcomes, measurements and remaining limitations.

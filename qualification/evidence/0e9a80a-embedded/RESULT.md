# Independent embedded qualification: 0e9a80a

Exact source: `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`.
A detached local checkout at `/tmp/aether-final-0e9-source` remained clean after
all builds. Source and kernel archives, commands, tool versions and binary hashes
are recorded alongside this report. Actual raw output is retained as gzip files;
`raw-log-index.json` records original paths and both compressed/raw hashes.

| Check | Result | Execution scope |
| --- | --- | --- |
| First ARM SDK campaign | PASS: 10 installed consumers, five architectures | Two Cortex-M0 QEMU executions; other architectures compile/link only |
| Repeated ARM SDK campaign | PASS: 10 installed consumers, five architectures | Two Cortex-M0 QEMU executions; other architectures compile/link only |
| SDK byte reproducibility | **FAIL** for all five profiles | All 15 static-library object payloads identical; archive-header timestamps differed |
| Generated C99 firmware | PASS | Actual QEMU Cortex-M0: Python golden/service lifecycle, floats and bounded UTF-8; observed stack 1,312 / 8,192 bytes |
| FreeRTOS | PASS | Actual pinned kernel on QEMU Cortex-M3; 128 notifications, 64 RPCs, 63 slow-consumer rejections, 64 reclaimed buffers |
| ThreadX | PASS | Actual pinned kernel Linux GNU simulator; one timer, 128 notifications, 64 RPCs, 63 slow-consumer rejections, 64 reclaimed buffers |
| Zephyr | PASS | Actual pinned kernel on QEMU Cortex-M3; one timer, 128 notifications, 64 RPCs, 63 slow-consumer rejections, 64 reclaimed buffers |
| AArch64 | PASS: 16/16 tests | GCC 13.3 cross build and actual QEMU user-mode execution, including core/model, C99 wire/lite and C++ interoperability |

FreeRTOS reported observed client/server stack usage 780 / 496 bytes, each from
6,144 reserved bytes. Zephyr reported client 852 / 6,144 and joined server
480 / 4,096 writable bytes. Sentinel/native stack observations include their
sampling scope and do not establish worst-case stack bounds or physical timing.
ThreadX uses its Linux simulator port and is not MCU execution. Zephyr retained
its QEMU startup message `Timer with period zero, disabling`; the application
native timer completion and terminal PASS were both observed.

The original reproducibility failure is retained and was reported before any
fix. GNU deterministic archive settings are corrected in a later commit; that
new commit requires a separate exact-source repeat result. Neither failed archive
was normalized or overwritten. The runtime results here retain their original
source identity and are not relabeled as runs of the later packaging commit.

All builds used at most two build jobs and ran serially. Kernel repositories were
consumed through pinned read-only Git archives. No dependency source was edited,
physical hardware accessed, eight-hour run performed, feature freeze declared,
or release published. Final Aeolus/Ouroboros integrated acceptance remains separate.

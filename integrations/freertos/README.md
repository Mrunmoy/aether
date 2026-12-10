# Actual FreeRTOS kernel qualification

This independently selectable firmware target runs the real ARM_CM3 FreeRTOS
kernel on QEMU `mps2-an385`. It is emulator execution, not physical-board
qualification or a mock RTOS model. It does not use Aeolus or Ouroboros.

## Run

Put a qualified ARM Embedded toolchain and `qemu-system-arm` on PATH, then run:

```sh
FREERTOS_KERNEL_REPO=/path/to/FreeRTOS-Kernel integrations/freertos/run.sh
```

The runner archives committed kernel revision
`6cd736cfeb90ad31223c3c74eb17be6c454863f8` into its own build directory. It never
consumes the dependency working tree or modifies that repository. Override
`FREERTOS_KERNEL_REVISION` to qualify another explicit revision, and
`AETHER_FREERTOS_BUILD_DIR` to select an independent build location. Required
tools, compilation, the firmware exit status, the terminal pass marker and the
allocation-symbol audit must all succeed. QEMU has a 30-second execution limit.
The kernel archive and its hash remain in the build directory; temporary source
extraction is removed after the run.

Manual CMake consumption is also supported:

```sh
cmake -S integrations/freertos -B build/freertos-manual \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/integrations/freertos/toolchain.cmake" \
  -DFREERTOS_KERNEL_DIR=/path/to/committed/kernel-snapshot \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build/freertos-manual
```

## Executed contracts

Two statically allocated tasks use Aether's public channel, endpoint, RPC,
publication and ownership APIs. FreeRTOS supplies preemptive task scheduling,
critical-section serialization and native task notifications. Aether creates
no threads, scheduler or executor.

- The client submits 64 asynchronous requests; the server validates each request
  and returns a correlated response through an ordinary channel.
- Capacity-one request exhaustion rejects a second request. Local cancellation
  and a timeout driven by actual FreeRTOS ticks retain collectable completions.
- Endpoint notifications wake the other task. Duplicate readiness publication
  coalesces, yielding exactly 128 native notifications over the 64 exchanges.
  The consumer acknowledges before draining. FreeRTOS notification counters
  preserve wakeups between leaving the critical section and entering the wait.
- Each request publishes a read-only buffer descriptor to a fast and slow
  subscriber. The fast task validates the actual payload and releases its lease.
  The slow subscriber retains one queued descriptor; the following 63 deliveries
  reject explicitly without delaying the fast subscriber.
- Producer references retire after publication. Unsubscribe releases the slow
  queued lease. Exactly 64 resources are reclaimed; no producer, resource or
  lease remains. Queues drain and endpoints unregister before successful exit.

Every Aether operation accessing these shared contexts occurs inside a task
critical section. Callbacks execute synchronously inside that section and do
not block. The task-ID authorization functions are a local test policy, not an
MPU protection mechanism. The fixture uses bounded four-byte buffers; it is not
DAQ throughput qualification. No interrupt use of Aether is exercised. The
server task is suspended after its workload; task deletion and arbitrary task
termination are not qualified here.

## Evidence and limitations

The recorded development run used ARM Embedded GCC 12.3.rel1 and QEMU 8.2.7,
with static kernel allocation enabled and dynamic kernel allocation disabled.
The runner saves `run.log`, `size.txt`, `symbols.txt`, `firmware.sha256`, kernel
revision and archive checksum. The linked executable has no unresolved symbols.
The allocation audit is symbol evidence, not a replacement for system-level
runtime instrumentation. Stack-overflow checking is enabled; stack high-water
and physical execution timing have not been measured.

Board startup, linker layout and FreeRTOS configuration derive from the
committed Clio runtime fixture at `949cdd5386ea114e6f83e10b701c94c3c1ac2cb9`.
Their existing MIT copyright notices are preserved. This fixture omits Clio's
application ISR test and introduces no Clio dependency. FreeRTOS retains its
upstream license in the archived source; no kernel sources are vendored here.

## Observed task stacks

The fixture enables the native `uxTaskGetStackHighWaterMark` API and samples both
static task stacks after the workload. The recorded development execution observed
780 bytes overwritten in the client and 496 in the server, out of 6,144 reserved
bytes each. Kernel fill-pattern scanning is an observation, not a worst-case proof:
reserved-but-unwritten frame bytes can remain undetected. It includes the task's
call history through sampling and excludes later reporting and the separate MSP
interrupt/exception stack. No task stack is repainted while active. Exact updated
firmware/source hashes, native counters and footprint are in `evidence/stack-*`.
The kernel dependency was archived read-only and was not modified.

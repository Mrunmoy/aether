# Actual ThreadX Linux simulator qualification

This standalone target links the actual ThreadX kernel and its `ports/linux/gnu`
simulator. It runs on Linux x86-64 using the kernel's native scheduling port.
It is not MCU emulation, physical hardware qualification, or a mock RTOS.

## Run

```sh
THREADX_REPO=/path/to/threadx integrations/threadx/run.sh
```

The runner archives committed revision
`4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae` from a local Git repository. No dirty
working-tree files are consumed and the dependency repository is never modified.
Only kernel, Linux-port, build and license inputs are archived; unrelated
upstream test trees contain absolute symlinks and are not build inputs.

Override `THREADX_REVISION` for a different explicit revision and
`AETHER_THREADX_BUILD_DIR` for an independent build directory. Required tools,
compilation, terminal exit status and the pass marker must all succeed. A
30-second process timeout bounds the run. The source archive, revision, checksum,
run log, binary hash and executable size remain in the build directory; temporary
kernel extraction is removed afterward.

Manual CMake use is supported:

```sh
cmake -S integrations/threadx -B build/threadx-manual \
  -DTHREADX_DIR=/path/to/committed/kernel-snapshot -DCMAKE_BUILD_TYPE=Release
cmake --build build/threadx-manual
```

## Executed behavior

Two application tasks use Aether's public channel, endpoint, asynchronous RPC,
publication and shared-buffer ownership APIs. ThreadX supplies scheduling, a
priority-inheriting mutex around shared Aether contexts, native semaphore
notifications and a one-shot `TX_TIMER`. The core itself creates no receiver
threads, locks or executor.

- 64 correlated request/response exchanges cross the two tasks.
- A capacity-one queue rejects an extra request without losing its predecessor.
- Local cancellation and a timer-driven deadline produce collectable terminal
  states. The actual native timer signals once; its tick advances the RPC clock.
- Duplicate readiness signals coalesce into exactly 128 native task wakeups.
  Acknowledgment precedes draining, and ThreadX semaphore tokens bridge the
  interval between unlocking the context and entering the wait.
- Two subscribers receive shared-buffer descriptors. The fast task checks actual
  payload bytes and releases its leases. A slow subscriber retains one queued
  delivery, causing 63 explicit independent rejections.
- Producer references retire after publication. Unsubscribe drains the remaining
  queued lease. Exactly 64 buffers reclaim, with zero remaining producers,
  resources or leases. Channels drain, endpoint handles invalidate, and the
  completed server task and native synchronization objects are deleted.

All checks remain active in Release. The task stacks and Aether storage are
caller-provided arrays. The Linux ThreadX port itself uses pthreads and hosted
allocation; this test does not claim that the entire simulator process has no
heap use or no platform-created threads. It introduces no additional Aether
receiver thread. Blocking mutex/wait operations belong to this optional task
integration and are not used from interrupt context.

## Lifecycle limitation found during qualification

An initial attempt to terminate the server immediately after its final response
aborted with `terminate called without an active exception`. The simulator port
uses `pthread_cancel` in `tx_thread_schedule.c`; cancellation can unwind through
active C++ `noexcept` frames or destructors. The final fixture waits, with a
bounded deadline, for `TX_COMPLETED` before termination and deletion.

This qualifies quiescent lifecycle cleanup only. Arbitrary asynchronous task
termination while Aether or C++ code is active remains unsupported by this
fixture. It must not be represented as passing recovery qualification. The
kernel was not patched to bypass this behavior. Resource access must quiesce
before ownership references retire, independently of task termination.

The authorization callbacks implement a local test policy, not protection-domain
isolation. Four-byte payloads establish accounting and integrity, not DAQ
throughput. No physical timing, MCU stack high-water, ISR use, ThreadX MCU port,
Aeolus or Ouroboros integration is qualified here.

The simulator build approach references the committed Clio fixture at
`949cdd5386ea114e6f83e10b701c94c3c1ac2cb9`. Existing MIT attribution is preserved;
this target does not depend on Clio. ThreadX retains its upstream license in
the source archive, and no kernel sources are vendored into Aether.

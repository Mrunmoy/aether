# Installed Aeolus-driven Aether native IPC

This document retains the historical candidate-package experiment. The pinned
runner replays fixture `7cd0d42e6d49ec799fabc8cc226cd66cb72ffef6`; it archives the
requested revision and does not build live working-tree sources. Do not substitute
current HEAD with the old SDK pins. Current CMake supports published Aether 0.1.0;
its native-poll and Aeolus 0.1.1 package checks are recorded in
[final physical qualification](../final_physical/REPORT.md).

This finite Linux fixture consumes **actual independently extracted packages**:

- Aether Linux IPC SDK from `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`, SHA-256
  `96f8ac43fc0c2ac289bd3a9418767c530113ec1aa81a96eb9c22cbcd9f25ebf6`.
- Aeolus 0.1.0 Linux x86-64 SDK, SHA-256
  `9d0d7f4b019219b1241610ef3af65c201d24d653012f407fe99f8334d75e9812`,
  whose `BUILD_COMMIT` says `c15354acaf6fb9f0c4a7e03b4a1d0967bbbfd24d`.

The Aeolus stamp is reported as package metadata; it does not prove an immutable
source-to-binary correspondence. The exact reviewed package bytes identify this
execution. Neither dependency repository is built, modified or searched as a
fallback. CMake resolves only extracted `aether::linux_ipc` and
`aeolus::core`, `aeolus::hosted`, `aeolus::linux` targets. Aether runtime inputs
remain the independently qualified frozen-runtime-compatible SDK.

## Workload and scheduling

A parent server opens an abstract local listener and execs a separate client.
Both authenticate same-effective-UID peers through Aether's native connection,
verify distinct process identities, and progress the resumable handshake. The
client issues 128 bounded 32-byte modeled sensor-transform RPCs; normal responses
contain a deterministic transformed sequence and every payload byte is checked.
There are eight retained pending entries and four slots per shared SPSC lane.

The initial client activation attempts up to eight submissions before its mandatory
end-of-batch wake; the server waits for that first wake before consuming. Four
slots therefore force deterministic full-lane rejection without relying on scheduling.
A five-millisecond modeled server processing stall also exercises timer-driven retry. Eight accepted calls are cancelled locally; their eventual replies are
classified against retained cancellation identities. Eight other requests are
intentionally answered with no response to exercise caller deadlines. The final
accounting is 112 successful, eight cancelled and eight timed out, all collected;
the server executes/decodes each accepted request once and publishes 120 replies.
A rejected response publication retains exactly one result for retry. It never
reruns a handler. Half-close/drain, descriptor-watch removal, connection teardown
and exact file-descriptor census recovery are checked. This is modeled service
work, not a hardware sensor or full DAQ/application integration.

The Aeolus mode registers native control/wake descriptor watches, modifies the
control interest during connection establishment, and cancels/unregisters watches
before teardown. It uses the real epoll reactor's `poll_ready_fds` and bounded
`executor::run_once` (four operations). Each callback drains at most two messages,
submits at most two requests (eight attempts in the initial capacity probe) and
scans at most eight retained tickets. Exhausting
the receive budget reschedules one coalesced readiness source so drained wake
credits cannot strand remaining shared messages. No recursive dispatch occurs.
One-shot timers target the nearest actual handshake/watchdog, pending-RPC, modeled
stall-resumption or explicit idle-probe deadline. The timer is cancelled/rearmed
only when that nearest deadline changes; there is no periodic progress fallback.
After draining/collecting all calls, the client waits idle for 25 ms and requires
exactly one deadline callback, recording actual idle elapsed time, source callbacks
and wait cycles. A second timer slot is filled/cancelled to verify
explicit timer-capacity rejection; there is no deferred-work capacity.

The standalone comparison uses the same program/application logic, storage,
payloads, native transport, bounds and deadlines, but uses native `poll` with the same nearest-real-deadline
timeout and no initialized Aeolus executor/reactor. The executable still
links Aeolus for its alternate mode and monotonic clock helper. This is an
execution-mechanism baseline, not a separately dependency-free binary. Three
repetitions alternate mode order. Context switches and elapsed times are retained
for accounting; they are not an isolated latency benchmark or a superiority claim.

Both processes have one application thread, verified repeatedly via `/proc`.
There are no Aether receiver threads, Aeolus worker threads or intermediate
payload queues. Aether owns two shared lanes; Aeolus stores coalesced source
readiness, watches and timers. The server's single retained response is application
result lifetime under output backpressure, not a transport staging queue. The
client ticket array contains identities/expected sequences only. The same fixture
state includes inactive Aeolus storage in baseline mode; footprint is not an
optimized standalone minimum. Kernel mapping/socket/epoll/eventfd resources and
host runtime allocations are not an allocation-free claim.

## Run and evidence

```sh
python3 qualification/integration/aeolus/run.py --revision 7cd0d42e6d49ec799fabc8cc226cd66cb72ffef6 \
  --aether-sdk /path/to/aether-linux-ipc-sdk-v2.0.0-0e9a80afe4c8-linux-x86_64.tar.gz \
  --aeolus-sdk /path/to/aeolus-0.1.0-linux-x86_64.tar.gz \
  --output /tmp/aether-aeolus-exact
```

The runner requires a new output directory, extracts privately, builds at most two
jobs, checks CMake package resolution, and bounds every invocation. Processes
lower priority to at least nice10; a fail-stop alarm bounds hangs. It preserves
source/package/binary hashes, compiler commands, complete logs, exact terminal
counts and per-process context switches/RSS. Source-derived copy inventory counts
shared frame movement and RPC framing/collection, including repeated local frame
encoding on rejected full-lane attempts; it is not hardware memory traffic. Publication and capacity notifications are combined into at most one peer wake
per progress activation (including half-close). Explicit Aether notification/read
attempts are counted; they are not
scheduler wakeup counts. Aeolus dispatched readiness/timer counts are separate.

An initial development check is not exact-commit evidence. Only a successful
runner manifest with a committed fixture revision establishes the retained run.
No dependency sources, runtime/core/protocol/transport/package inputs, ongoing
campaigns or publication state are changed by this fixture.

## Historical scope and limits

This is actual Aeolus package integration, not the final Aether/Aeolus/Ouroboros
acceptance workload. Ouroboros remains outside it. There is no new endurance or
physical/RTOS qualification. Parent/child startup, modeled computation and Linux
scheduler activity are included in resource observations.

Both original owner findings were subsequently resolved and independently checked
in published Aeolus 0.1.1; see [owner review](../../../docs/AEOLUS_OWNER_REVIEW.md).
The following describes this older experiment only.

Owner review identified Aeolus's relative-timeout retry after EINTR and ignored
wake-write errors as concerns. This fixture does not inject either failure path
and does not qualify or patch them. Its watchdog is fail-stop only and never
intentionally fires in a passing run. Single-owner callback delivery does not
establish arbitrary concurrent notification/registration or fd-reuse correctness.
Aeolus synchronization is its hosted mutex adapter; no claim of lock-free progress
or suitability for interrupt context is made.

Retained exact-source results and limits: [evidence/RESULT.md](evidence/RESULT.md).

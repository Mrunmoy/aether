# Native multi-process DAQ campaign

This Linux workload uses installed public Aether core and shared-memory packages.
One producer and four independent consumer processes represent DSP, storage,
networking and diagnostics. Each process owns one application thread; no executor
or receiver thread is created. The platform fixture supplies anonymous shared
mappings and eventfd readiness. It is independent of Aeolus and Ouroboros.

The producer fills one 4096-byte acquisition block every 25 ms (configured
160 KiB/s), publishes shared descriptors, then releases its producer reference.
Storage deliberately stops consuming acquisition descriptors for 2.5 seconds
at the start of every five-second interval. Its RPC service remains responsive.
Other consumers continue independently. Consumers validate every payload byte,
finish borrowed access, and return a 12-byte lease acknowledgement. This models
storage processing stalls; it does not perform filesystem or network I/O.

All contexts and caller-owned storage persist for the campaign. Resource and
lease slots are reused only through their public lifecycle APIs. Each second,
four RPCs per consumer exercise reverse-order replies, local cancellation,
explicit expiry and late-response handling. Every accepted operation has exact
terminal accounting. Shutdown drains accepted data and joins consumers before
subscription cleanup. A fixed watchdog bounds failure; children terminate if
the parent dies.

## Queue and wakeup inventory

Each consumer has a publication queue (storage 64, others 16), an acknowledgement
queue 128, and request/response queues 8 each. The separate control queues keep
RPC available while reliable acquisition delivery is backpressured. The ACK
capacity covers a full processing batch plus concurrently refilled acquisition
slots. These are actual transport lanes; no local staging channels are used.
Resource 128/lease 512 tables track ownership, not additional payload queues.

Four eventfds wake consumers; one shared eventfd wakes the producer. Each process
acknowledges readiness before draining queues. Publication and RPC work in one
activation share a single peer signal. Consumers do not periodically poll:
only stalled storage arms its resume deadline. Producer timer wakes follow the
absolute acquisition schedule; shutdown uses a bounded watchdog wait.

Acquisition data is written once and read from shared memory; it is never copied
into subscriber queues. Descriptors and acknowledgements are copied by the
transport. Thread census, high-water RSS, context-switch counts, peak ownership
and delivery totals are reported. Context-switch measurements include the native
platform fixture and scheduler behavior, and are not claims of minimum overhead.

## Execution

Build/install the core and shared-memory SDKs, then configure this directory with
`CMAKE_PREFIX_PATH` pointing only to those installations. The executable accepts
an integer duration in seconds, from 1 through 28800; default 8. Eight seconds is a
development smoke covering two complete storage stalls. A final endurance run
requires a frozen exact commit, binary hashes and at least 28800 continuous seconds.
Do not interpret a short run as endurance acceptance.

The shared mappings assume compliant same-ABI peers. Handles are checked against
the known resource table, but this fixture does not enforce protection against
a peer with unrestricted write access to the mapping. It does not yet inject
peer termination or use generated system-service contracts; those remain separate
qualification work. Final integrated DAQ acceptance additionally requires the
qualified installed Aeolus/Ouroboros packages.

`run.sh [seconds] [revision]` builds the exact committed archive, installs and
extracts its SDK, then builds this workload against that extracted package.
It preserves source/SDK/binary hashes, compiler/configuration, run output and
terminal status in a new private `/tmp` directory (or empty `AETHER_DAQ_OUTPUT`).
Uncommitted files are not consumed. Use the final frozen commit for endurance;
a development run remains development evidence regardless of its duration.

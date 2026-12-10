# Deterministic acquisition and storage-stall model

This independently executable host example uses the public channel, ownership
ledger, and publisher APIs. It advances 1,000 logical 25 ms ticks, representing
25 seconds of acquisition at one 4 KiB block per tick: **160 KiB/s of simulated
source traffic**. It does not sleep or measure wall-clock throughput.

Four consumers subscribe to shared-buffer descriptors: DSP, storage, networking,
and diagnostics. The three fast consumers each have a one-entry channel and
consume every tick. Storage has a 64-entry channel, stalls for the first 100 ticks
of each 200-tick cycle (2.5 seconds every 5 seconds), and consumes up to two
descriptors per non-stalled tick. Publication occurs before consumption, including
the first tick after each stall. Therefore this schedule explicitly rejects 37
storage deliveries per cycle: 185 total, while accepting and consuming 815.

All three fast consumers must receive all 1,000 blocks. Every delivered block
is checked byte-for-byte against its acquisition sequence, and duplicate
consumption is rejected. Every storage block must be either consumed once or
explicitly rejected. No payload is copied during fan-out: each consumer resolves
the descriptor into the same caller-owned payload array while holding its own
ledger lease.

The model supplies 128 resource entries, 128 actual 4 KiB payload arrays, and 512
lease entries. Platform callbacks check producer/borrower identities, descriptor
generation and range, resource liveness, and active-read counts before reclamation.
The producer releases its reference immediately after publication. Reclamation
must wait until every accepted delivery's consumer releases its lease. After
shutdown and drain, resources, producer references, leases, and pending reclaims
must all be zero, with exactly 1,000 registrations and reclamations.

The application uses caller-owned arrays and no explicit heap allocation. Output
reports initial/final ledger counts, every subscriber's accepted/rejected/consumed
counts, reference accounting, peak resource usage, and `sizeof`-based storage
costs for the selected ABI. Reported caller storage includes the payload arrays,
accounting arrays, and communication backing storage; communication object sizes
are reported separately. This is not a stack high-water or executable-size report,
and hosted standard I/O is outside the communication core.

Standalone build from the repository root:

```sh
g++ -std=c++20 -O2 -DNDEBUG -fno-exceptions -fno-rtti -Icore/include \
    core/src/channel.cpp core/src/ownership.cpp core/src/pubsub.cpp \
    core/examples/daq/main.cpp -o /tmp/aether-daq-model
/tmp/aether-daq-model
```

All checks remain active in Release builds. This is a serialized host-side
integration model. It does not qualify independent processes, native storage,
real-time scheduling, actual device DMA, hardware throughput, or the required
continuous eight-hour DAQ campaign.

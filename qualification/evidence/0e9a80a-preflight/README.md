# Candidate campaign preflights

All five eight-second preflights passed against exact committed source
`0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`. Each runner built its own archive;
DAQ also extracted independently installed runtimes and generator tooling.
These finite preflights do not count toward any eight-hour campaign.

The shared/RPC/lifecycle runners each passed their short native preflight tests.
All workloads reported zero integrity failures and persistent runtime contexts.
Lifecycle reaped four normal exits and four killed peers, retired held leases,
preserved live borrowers and retried failed reclaims. All eight resources and
24 leases balanced; descriptors returned to baseline. DAQ produced/reclaimed
320 blocks with four typed services and one thread per process; storage rejection
remained independent of fast consumers. Stream parser recovery retained two
contexts throughout and reported stable sampled RSS.

Manifests retain source and executable hashes, seeds, pacing, timestamps and exit
codes. Adjacent raw terminal results preserve actual counts and memory limits.
Full build outputs remain under the recorded temporary root. Resource/RSS counts
are observations, not allocator interception or proof of platform security.
Concurrent preflight execution and other host activity are not latency benchmarks.

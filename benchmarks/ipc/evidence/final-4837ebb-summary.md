# Final finite host IPC measurements

Harness: `4837ebb22b55e2f71282a32a65f57d23179eef22`.
Installed Linux SDK: `0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551`.

Three rotating repetitions; each has 1,000 warmup and 10,000 validated samples.
Both processes passed the tracer check and ran at nice 10. They were unpinned
within CPUs 0–11; actual masks and sample CPU observations are retained. The host
was an Intel i7-8700K, powersave governor, initial load average 7.69.
CPU frequency, scheduling and other workloads were uncontrolled. No outliers
were removed, no repetitions were pooled, and no superiority claim is inferred.

Latency values below are microseconds. Throughput includes measured-phase
validation, timing and bookkeeping. RPC is a separate 32-byte application case
with pending/window 8 (48/52-byte transport frames); the other modes use 64 bytes
and one outstanding exchange. Do not compare these as matched-payload RPC results.

## Forward one-way receive latency

| Mode | Repetition | p50 µs | p95 µs | p99 µs | max µs | Exchanges/s |
|---|---:|---:|---:|---:|---:|---:|
| aether | 1 | 3.130 | 3.939 | 6.427 | 1776.568 | 130640 |
| direct | 1 | 3.091 | 4.333 | 6.306 | 3315.344 | 108133 |
| seqpacket | 1 | 4.159 | 5.477 | 9.500 | 1839.846 | 88434 |
| rpc | 1 | 5.317 | 7.839 | 9.470 | 30.246 | 531661 |
| direct | 2 | 2.901 | 3.965 | 6.441 | 2157.044 | 124748 |
| seqpacket | 2 | 4.315 | 5.728 | 8.531 | 2981.067 | 94471 |
| rpc | 2 | 5.558 | 8.152 | 10.172 | 79.680 | 461217 |
| aether | 2 | 3.013 | 3.857 | 5.779 | 1679.422 | 149650 |
| seqpacket | 3 | 4.376 | 5.875 | 8.637 | 3757.438 | 84114 |
| rpc | 3 | 3.161 | 5.271 | 7.342 | 20.631 | 656818 |
| aether | 3 | 3.048 | 3.974 | 5.946 | 2136.604 | 124151 |
| direct | 3 | 3.202 | 4.089 | 6.194 | 3615.971 | 120901 |

## Reply one-way receive latency

| Mode | Repetition | p50 µs | p95 µs | p99 µs | max µs | Exchanges/s |
|---|---:|---:|---:|---:|---:|---:|
| aether | 1 | 2.887 | 4.117 | 6.445 | 1470.225 | 130640 |
| direct | 1 | 2.768 | 3.907 | 7.071 | 1212.649 | 108133 |
| seqpacket | 1 | 4.203 | 5.506 | 9.072 | 2236.113 | 88434 |
| rpc | 1 | 2.126 | 4.933 | 5.397 | 45.669 | 531661 |
| direct | 2 | 3.110 | 4.243 | 6.234 | 1618.181 | 124748 |
| seqpacket | 2 | 4.196 | 5.233 | 7.769 | 1506.139 | 94471 |
| rpc | 2 | 2.590 | 5.648 | 6.446 | 78.275 | 461217 |
| aether | 2 | 2.798 | 3.750 | 5.476 | 406.396 | 149650 |
| seqpacket | 3 | 4.263 | 5.602 | 8.789 | 2151.020 | 84114 |
| rpc | 3 | 2.059 | 5.038 | 5.612 | 29.527 | 656818 |
| aether | 3 | 2.824 | 3.860 | 6.053 | 2144.985 | 124151 |
| direct | 3 | 3.155 | 3.907 | 6.175 | 1632.044 | 120901 |

## RTT / RPC completion latency

| Mode | Repetition | p50 µs | p95 µs | p99 µs | max µs | Exchanges/s |
|---|---:|---:|---:|---:|---:|---:|
| aether | 1 | 6.227 | 8.379 | 12.386 | 1782.822 | 130640 |
| direct | 1 | 6.057 | 8.382 | 12.761 | 3324.646 | 108133 |
| seqpacket | 1 | 8.487 | 11.471 | 18.921 | 2240.839 | 88434 |
| rpc | 1 | 7.790 | 10.804 | 13.403 | 49.882 | 531661 |
| direct | 2 | 6.239 | 8.515 | 12.471 | 2177.878 | 124748 |
| seqpacket | 2 | 8.598 | 11.124 | 16.318 | 2996.438 | 94471 |
| rpc | 2 | 8.445 | 11.755 | 15.526 | 99.011 | 461217 |
| aether | 2 | 6.116 | 7.742 | 10.615 | 1688.273 | 149650 |
| seqpacket | 3 | 8.725 | 11.571 | 17.060 | 3768.786 | 84114 |
| rpc | 3 | 5.783 | 8.532 | 10.042 | 32.588 | 656818 |
| aether | 3 | 6.151 | 8.145 | 11.947 | 2172.757 | 124151 |
| direct | 3 | 6.476 | 8.153 | 12.232 | 3625.088 | 120901 |

The readable results JSON retains every process resource delta, affinity mask,
observed CPU set, RSS high-water mark, memory bound, syscall attempt/byte count,
EINTR count and source-derived logical copy inventory. Copy inventory is not
measured memory-bus traffic, and eventfd writes are not scheduler wake counts.
All 120,000 individual sample rows, original checksums, logs, compiler config,
exact harness source and executable are preserved losslessly in the archive.
Setup/discovery/authorization and teardown are excluded. This does not qualify
physical hardware, RTOS timing, eight-hour endurance or release eligibility.

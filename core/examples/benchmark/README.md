# Inline communication microbenchmark

`tools/build.sh benchmark` runs two equivalent same-context 64-byte transfer
workloads: direct buffer copy, and capacity-one channel send plus receive. Each
uses the same indirect harness call, input mutation, checksum accumulation and
post-batch integrity checks. There are 1,000 warmup operations and 1,000 measured
batches of 64 operations per workload. No separate worker or wakeup is involved.

Standard output is raw CSV; standard error reports ABI object sizes and nearest-
rank P50/P95/P99/maximum **batch-average** nanoseconds per operation. These are
not individual-message tail latencies. Clock overhead is amortized over each
batch. Scheduler interference, CPU frequency and cache state are uncontrolled.
The direct path copies once; the channel copies into and out of its owned slot.
This copy count follows from the implementation, not hardware tracing.

The direct baseline does not implement backpressure or lifecycle checks. Results
show the cost of the configured communication contract; they do not establish
superiority over another IPC system or represent interprocess/MCU performance.
Preserve raw output, compiler/build settings, revision and host configuration
when recording measurements. Repeat or extend the benchmark for a specific
application before drawing conclusions.

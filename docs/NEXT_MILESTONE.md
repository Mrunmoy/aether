# Next integration and platform milestone

The owner deferred the ecosystem acceptance gate from standalone v0.1.0.
The following remain open and require new evidence:

- Consume qualified published Aeolus and Ouroboros packages through public APIs.
- Demonstrate Aether alone, each dependency separately, and all three together.
- Qualify realistic multiprocess DAQ with asynchronous RPC, subscriptions,
  timers, shared-buffer ownership, backpressure and response-output-full retry.
- Account for queues, copies, threads and context switches; investigate every
  unnecessary additional mechanism rather than infer efficiency from throughput.
- Resolve the Aeolus findings in AEOLUS_OWNER_REVIEW.md with its owner.
- Expand native platform coverage beyond hosted CI and add physical-board,
  UART/USB, timing, DMA and hardware floating-point qualification.

Do not change dependency repositories. Report missing public capabilities or
integration defects to their owners. Reference adapters remain development aids,
not substitutes for final independently installed published-package evidence.

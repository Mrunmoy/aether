# Published Aeolus v0.1.1 owner review

Both historical findings in `docs/AEOLUS_OWNER_REVIEW.md` are resolved in the
published v0.1.1 implementation within the tested contracts. No Aeolus source
or binary was modified. This review does not qualify the combined physical
integration campaign.

The downloaded source revision is
`4c814b9c87195cea27483d6d28d1f1d6dbcb6892`. Publisher `SHA256SUMS.txt`
verification passed. Source archive SHA-256:
`e83444cc87466b129838ffc3f8e72433de365602393ef7a977754118e254f77c`.
The test executables link the extracted Linux x86-64 package, not a locally
rebuilt replacement. The public source archive supplies its unchanged seven
Linux reactor tests.

## Interrupted absolute wait

`src/platforms/linux/linux_epoll.cpp`, `wait_until_internal`, recomputes the
relative timeout from the original absolute deadline before each retry.
The published regression sends ordinary signals during a timer wait and checks
both elapsed time and thread CPU time. Expired deadlines and indefinite waits
interrupted before a subsequent wake also pass.

## Wake-write handling

`wake_bridge` retries `EINTR`, treats `EAGAIN`/`EWOULDBLOCK` as an already-readable
saturated eventfd, and records other failures. Public health, errno and count
accessors expose the failure; subsequent waits return `platform_error`.
The published saturation and closed-descriptor tests pass.

The independent `wake_fault_test.cpp` intercepts only writes to the reactor's
specific eventfd at link time. It injects one `EINTR` followed by a real write,
one `EIO`, and one short write. It requires exactly two attempts for `EINTR`,
zero wake errors after recovery, and one observable error plus rejected waits
for the other cases. These deterministic injections qualify error branches;
they are not observations of naturally occurring hardware faults. No claim is
made that an already blocked indefinite wait can recover from arbitrary kernel
or descriptor corruption without another event.

## Reproduction

Extract the checksum-verified source and Linux binary assets independently.
Supply a Google Test source directory; it is test infrastructure only.

```sh
cmake -S qualification/integration/final_physical/aeolus_review -B /tmp/aeolus-review \
  -DCMAKE_PREFIX_PATH=/path/to/extracted/aeolus-0.1.1-linux-x86_64 \
  -DAEOLUS_SOURCE=/path/to/extracted/aeolus-0.1.1 \
  -DGTEST_SOURCE=/path/to/googletest
cmake --build /tmp/aeolus-review -j2
ctest --test-dir /tmp/aeolus-review --output-on-failure
```

Observed result: seven published tests and the independent three-case fault
injection test passed. Raw output is retained in `evidence/`. Timing thresholds
are finite regression checks, not hard real-time guarantees.

# Aeolus package and public-API owner review

> Update (2026-12-13): both runtime findings below are resolved in the published
> Aeolus v0.1.1 implementation at `4c814b9c87195cea27483d6d28d1f1d6dbcb6892`.
> Seven published reactor tests and independent wake-write fault injection pass
> against the downloaded, checksum-verified Linux binary package. See the
> [reproducible review](../qualification/integration/final_physical/aeolus_review/README.md).
> The original observations remain below as historical evidence. Separate ARM32
> package/toolchain findings are recorded in the
> [physical Pi qualification](../qualification/integration/final_physical/raspberry_pi/README.md).

Read-only review on 2026-12-10, reported in the Aether engineering conversation.
No dependency repository was edited, built in place, or patched. The findings
below are static observations for owner confirmation, not reproduced failures.

## Candidate and qualification identity

- Public source: `c15354acaf6fb9f0c4a7e03b4a1d0967bbbfd24d`, Aeolus 0.1.0.
- Independently extractable package: `aeolus-0.1.0-linux-x86_64.tar.gz`.
- Package SHA-256: `9d0d7f4b019219b1241610ef3af65c201d24d653012f407fe99f8334d75e9812`.
- `BUILD_COMMIT` names the same `c15354a` revision. Exported targets include
  `aeolus::core`, `aeolus::hosted`, and `aeolus::linux`.
- The committed engineering journal records four completed continuous
  28,800-second campaigns on `ded10e88c13ebb03b221a697d91d744aadcb64d0`, binary
  SHA-256 `e9e958a2de679e0fe39a2c30dd92099587416ed11c576142cfed3570d104cb21`.
  The subsequent source diff through `c15354a` changes documentation only.

These are owner qualification records and observed package identities. Aether's
own installed-package integration records are separate evidence and do not
retroactively qualify every dependency platform or failure path.

## Absolute deadline after an interrupted native wait

In committed `src/platforms/linux/linux_epoll.cpp`, `wait_until_bridge`
(lines 324–345) converts the absolute deadline into a relative millisecond
timeout once. `wait_internal` (lines 373–378) repeats `epoll_wait` after `EINTR`
using that original relative timeout. Repeated ordinary signals can therefore
extend the wait beyond the requested absolute deadline.

Aether needs timer/deadline progress to remain bounded when waits are interrupted.
Please review recomputing the remaining interval from the absolute deadline on
retry, or returning to the executor so it can re-evaluate the deadline. Aether
does not patch or silently replace this dependency behavior. Signal-interrupted
deadline handling is not claimed qualified by the integration demonstration.

## Native wake-write error handling

`wake_bridge` (lines 348–355) records the result of the eventfd write in an unused
boolean. It does not distinguish an already-readable saturated eventfd from an
interrupted or other failed write. Depending on the error and pending state,
discarding a failed wake can leave progress dependent on another event.

Please confirm the intended error contract, including whether an interrupted
write is retried and how other failures are surfaced. This is a static handling
gap, not a claim that a lost wake was observed in the Aether workload.

## Exact package provenance and installed Linux qualification

The committed packaging script builds the working tree and writes its `HEAD`
into `BUILD_COMMIT`; the separate source archive is commit-pinned. That stamp
alone does not prove that every packaged binary used only that committed source.
The committed installed consumer links `aeolus::core` and `aeolus::c_api`, rather
than the exported Linux reactor. The journal records Linux execution, but does
not itself tie an extracted Linux package run to this package digest.

Please provide or confirm the exact package build inputs and corresponding
Linux installed-consumer/raw qualification records before final integrated
acceptance. Aether can exercise the actual extracted Linux targets now and
retain their package hashes; that does not substitute for missing dependency
qualification provenance.

Ouroboros remains independently required. Its checked committed checkout is
`4fed4da8cacadd37b8ab2eb37b88fe761ca4a2dd`, with no completed replacement qualified
package established. No final all-three acceptance or publication is authorized.

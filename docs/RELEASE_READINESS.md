# Publication procedure

The owner authorized standalone v0.1.0 from baseline
`b0edd2b1d78963ae1e33bea492342c05ccad0322` on 2026-12-11.
Ecosystem integration is deferred to the next milestone, not claimed complete.
See [release scope](RELEASE_v0.1.0.md) and [pending work](NEXT_MILESTONE.md).

Publication uses `tools/build.sh` and `tools/release.sh`. The full GitHub matrix
runs Linux/macOS/Windows core, installed-consumer and byte-stream checks,
applicable native hosted adapters, Linux Clang, sanitizers, allocation checks,
examples, IPC, TSan, Python, independent C99 and committed-source SDK packaging.
The `ci-success` aggregator requires every matrix job to succeed. Protected main
requires this strict check and resolved conversations, blocks force pushes and
deletion, and requires a PR (zero independent approvals for the sole owner).
Merged branches are automatically deleted.

Both automatic and explicitly authorized manual releases require a genuine
merged PR whose merge SHA exactly equals the selected main commit, successful
exact-revision main **push** CI, canonical committed version, repository identity,
no duplicate tag/release and exact owner acceptance SHA. PR or manual CI does not
substitute for main-push CI. `AETHER_RELEASE_AUTHORIZED=true` enables publication;
`AETHER_RELEASE_ACCEPTED_SHA` identifies the exact authorized revision. The
`release` environment permits protected branches only. Manual dispatch additionally
requires `authorize=true`. Release concurrency is serialized. All gates are
rechecked immediately before publication.

Legacy v1.1.0/v1.2.0 are verified against their original commit identities and
excluded from the version-reset ordering comparison. Every other stable version
participates in monotonic ordering, and duplicates are always rejected. No tags
or existing releases are replaced or deleted.

Packages are built from a committed source archive on a fresh runner, including
eight host/tooling/development SDKs and five ARM profiles. Extracted consumers
run before publication; source/SDK archives, provenance, ARM summary and checksums
are the only assets collected. Raw evidence archives and private working trees
are excluded. After publication, actual downloaded archives must pass checksum,
manifest and applicable installed-consumer verification.

Historical local candidate packaging and execution evidence retains its original
2.0.0 development version and original revisions. The v0.1.0 packages are freshly
built and checked at the final publication revision; earlier evidence is not
restamped. See LOCAL_CANDIDATE.md and qualification/FREEZE.md for provenance.

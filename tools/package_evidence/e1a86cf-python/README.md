# Corrected Python SDK delivery qualification

Exact packaging revision: `e1a86cf4d0aaff8bfa9a80cfff84bb14b4ba7773`.
Frozen runtime: `4837ebb22b55e2f71282a32a65f57d23179eef22`.
This correction installs the project licence in the independent Python stream SDK
and explicitly installs CI's pytest range before release packaging. Examples are
supplied in the accompanying source archive, not duplicated into each SDK.

**The Python SDK from `0e9a80a` is superseded for delivery because it omitted the
licence.** Its earlier execution evidence remains historical; the omission is not
concealed by relabelling that old archive. Other earlier SDK scopes are unchanged.

Two independent local package runs use the full committed SHA:

```
AETHER_PACKAGE_SDKS=python nice -n 10 python3 tools/release_gate.py package \
  --sha e1a86cf4d0aaff8bfa9a80cfff84bb14b4ba7773 \
  --out /tmp/aether-sdk-e1a86cf-python-run1
# Repeat with --out /tmp/aether-sdk-e1a86cf-python-run2
```

The initial accidental short-SHA invocation was rejected before build/output;
its diagnostic is retained. Both actual package runs use the exact full SHA.
All sources are extracted from `git archive`; working-tree edits are excluded.
Native socket/PTY consumers run outside the sandbox. Build concurrency is two
jobs and the whole package process runs at nice +10. No campaigns were rebuilt,
restarted, signalled or otherwise modified.

Python-only selection builds temporary core/lite/IDL dependencies for actual
extracted-library cross-language consumers. Those dependencies are not distributed
inside the Python SDK. Each run executes 12 core tests, 3 C99 runtime tests, 139
IDL tests, 2 installed C++/C99/Python contract tests and all 16 extracted Python
stream tests, including the installed CLI and C99 socketpair/PTY peers.

`runtime-comparison.json` verifies all 156 recorded runtime/build blob entries
remain identical to the frozen revision. The only non-documentation/evidence
changes are the Python tooling install directive and release workflow dependency
setup; no compilation flags or runtime source changed.

Raw complete logs are losslessly compressed. `comparison.json` records all output
byte comparisons, `licence-verification.json` records licence bytes/hashes from
both extracted Python SDKs versus each archived root LICENSE, and `inventory.json`
records installed content and manifests. `run*-SHA256SUMS`, provenance and source
hashes retain exact identity. The actual source/SDK archives remain in the named
`/tmp` directories; SHA256SUMS protects this durable evidence bundle.

This is local corrected-package qualification, not native macOS/Windows or
physical UART qualification, a GitHub workflow execution, endurance acceptance,
a new runtime freeze or publication authorization.

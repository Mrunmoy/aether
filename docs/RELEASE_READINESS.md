# CI and release readiness

The workflows and tooling are prepared locally. Nothing has been pushed, tagged,
published or dispatched, and no repository settings have been changed. The
implementation is frozen at `4837ebb22b55e2f71282a32a65f57d23179eef22`; its
independent qualification is **not** final integrated release acceptance. Actual
independently installed, qualified Aeolus and Ouroboros APIs must pass the
required standalone, event-driven, bounded-buffer and realistic multi-process
DAQ scenarios before an owner authorizes publication. Reference adapters do not
satisfy this requirement.

## Hosted CI

`Aether CI` runs on pull requests to `main`, pushes to `main`, and manual dispatch.
Only GitHub-hosted runners are selected. `core` covers Ubuntu 24.04, macOS 14 and
Windows 2022 through `tools/build.sh debug`, `release`, `consume`, `codegen` and `byte-stream`; macOS and Windows also
exercise the explicitly opted-in hosted adapter.
The Linux qualification job adds Clang, ASan/UBSan, allocation interception,
examples, shared-memory and native IPC tests, hosted POSIX development tests,
byte-stream tests, TSan, a separately configured C-only C99 library, and
commit-pinned package production. `ci-success` requires both job groups to pass.
Core target contracts select C++20; protocol targets select C99. Windows/MSVC
language support requires actual target compilation and execution; it is not
established by this workflow configuration. CI does not claim RTOS, hardware, soak or external-library
acceptance. Local RTOS/emulator evidence remains separate.

These workflows have not run on GitHub. Native macOS and Windows have not been executed
in this environment. Windows cross-compilation and Wine compatibility evidence
are recorded separately; they do not establish native Windows qualification. Local YAML parsing is not an Actions execution result.
The former hosted legacy-library CI has been replaced by the current portable
core qualification; full legacy tests are not implied by the new green check.

## Release decision and privileges

`Aether Release` listens for completion of `Aether CI`. Automatic eligibility
requires a successful, completed **push to main** CI run for the exact selected
40-character SHA in `Mrunmoy/aether`. Pull-request and manually dispatched CI
runs cannot establish release eligibility. The gate re-queries the GitHub API,
checks the workflow path and both repository identities, queries the PRs
associated with the commit and then each full PR record. At least one PR must
be genuinely merged, closed, target this repository's `main`, and have a
`merge_commit_sha` exactly equal to the selected revision. A direct push gets
CI but cannot automatically release without that exact matching merged PR.
The revision must remain an ancestor of current `main`.

The version comes from the selected commit's root CMake project. Only canonical
`vMAJOR.MINOR.PATCH` versions are supported. Existing tags and all releases
(including drafts visible to the token) reject duplicate versions. The selected
version must exceed every existing stable version. A source change must bump
its committed project version to produce another release. `next-version`
suggests a version using committed HEAD and locally available tags; it does not
fetch, edit files or establish remote eligibility.

Gate code is checked out from trusted `main`, never a triggering PR. Only after
the gate passes does a separate read-only-token job build the selected main
revision. No PR workflow artifact or cache is consumed. The publication job
uses trusted main code and downloads only the package produced by this same
release run. It repeats the remote gate after environment approval, checks
artifact checksums and exact provenance SHA/version, then calls
`gh release create --target <exact SHA>` to create a real GitHub release and
attach archives, provenance and checksums. The release command also creates the
tag if absent. There is no tag-push release trigger. Release concurrency is
serialized without cancelling an active release; remote duplicate checks are
repeated immediately before creation. If a separate external publisher races
this workflow, GitHub's duplicate release failure must be resolved by the owner;
the workflow never overwrites assets or deletes tags/releases automatically.

Manual release dispatch is restricted to the main workflow ref and requires
`authorize=true`. It still requires the same exact-revision successful
main-push CI, merged PR, version, acceptance and environment checks. Dispatch
is not itself permission to bypass any gate.

## Owner setup required later

Keep the following disabled/unset until final integration and publication are
explicitly authorized. These are instructions for the owner, not settings
applied by this work.

1. Protect `main`: require reviewed PRs, the `ci-success` check from GitHub
   Actions, and up-to-date branches as appropriate. Restrict bypass and direct
   pushes; review changes to workflows and release tools. Do not enable a merge
   queue without adding and qualifying its required CI event first.
2. Create the `release` environment **before enabling publication**, with required
   reviewers, prevention of self-review, no administrator bypass where supported,
   and deployment branches restricted to `main`. Verify the repository's plan
   supports these protections. Merely naming an environment in YAML does not
   configure protection rules; an unprotected environment is insufficient.
3. Preserve default read-only workflow permissions. Only `publish` declares
   `contents: write`; API checks need `actions: read` and `pull-requests: read`.
   Do not add personal tokens or secrets to build/test jobs.
4. After actual dependency and platform qualification is reviewed, set repository
   variable `AETHER_INTEGRATED_ACCEPTANCE_SHA` to the **exact accepted commit**.
   Record dependency package versions/digests, actual DAQ results and copies,
   queues, threads/context-switch accounting in the qualification record. This
   variable is an owner attestation, not automated integration evidence.
5. Only after explicit publication authorization set repository variable
   `AETHER_RELEASE_AUTHORIZED` to the literal `true`. It is default-disabled:
   absent, false or any other value skips release jobs. Reviewers must then
   approve the protected environment job. Remove authorization or advance the
   acceptance SHA only after separately reviewing another candidate.

## Local commands

```sh
tools/release.sh help
tools/release.sh next-version
tools/release.sh package --sha "$(git rev-parse HEAD)" --out /tmp/aether-package
# Read-only GitHub queries; authenticated gh and network access required:
tools/release.sh list
tools/release.sh check --sha <full-commit-sha>
# External action: run only after explicit authorization, never during preparation:
tools/release.sh trigger --sha <full-commit-sha> --authorize-dispatch
```

`package` requires Git, Bash, Python with `tarfile`'s data extraction filter
(Python 3.12 is used in CI), CMake, a C/C++ compiler and archive support. It
requires an empty output directory. It archives the exact commit, extracts a
private temporary snapshot, runs that snapshot's canonical release and installed
consumer checks, installs selected SDKs and creates their archives. Dirty/untracked
working-tree source never enters the package. Source archives exclude submodule
contents; dependency packages are not bundled. The Linux default inventory contains core/wire, pure-C99 lite, standalone shared
memory, Linux IPC, byte-stream (including core/wire), and architecture-independent
IDL tooling and Python stream SDKs. Each archive
records its exact source revision and is extracted before consumer validation.
An explicit `AETHER_PACKAGE_SDKS=hosted-dev` selection builds a Linux POSIX
development SDK containing core/shared memory and hosted IPC. Its manifest marks
it development-only and native macOS/Windows qualification false; it is not a
production native-platform SDK.
These are not cross-platform binaries or a final release candidate declaration.
Checksums provide integrity, not signed provenance. Two complete package runs at
`0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551` produced byte-identical source and all
eight native/language SDK archives, including opt-in hosted-development; see the
[retained package evidence](../tools/package_evidence/0e9a80a-all/README.md).
The corrected five-profile ARM SDK repeat passed at the frozen `4837ebb`
revision. These observations do not guarantee reproducibility on other
hosts/toolchains.
There is no publication command in the local helper; `trigger` performs a
workflow dispatch only and refuses without its explicit flag. `check` and
`list` are read-only API operations; `check` does not grant authorization.

## Current retained independent qualification

[Native qualification at `0e9a80a`](../qualification/evidence/0e9a80a-native/README.md)
passed 30/30 GCC and ASan/UBSan CTests, 139 generator tests, 16 Python stream tests,
allocation interception and 14/14 TSan tests. The retained runtime/build blob
inventory establishes unchanged inputs through `4837ebb`; earlier results are
not relabeled as executions of the later revision.
[Embedded qualification](../qualification/evidence/0e9a80a-embedded/RESULT.md)
records generated M0, actual RTOS fixtures and 16/16 AArch64 tests.
[Eight SDK selections](../tools/package_evidence/0e9a80a-all/README.md) passed
independent extracted consumers and repeat builds. The
[corrected ARM record](../tools/package_consumers/arm/evidence/4837ebb-reproducible/RESULT.md)
records five identical repeated archives, 20 consumer builds and four M0 runs,
while preserving the original archive timestamp failure.

Final finite [IPC](../benchmarks/ipc/evidence/final-4837ebb-summary.md) and
[ThreadX simulator](../benchmarks/rtos/evidence/frozen-4837ebb/README.md) measurements
are retained. All [five eight-hour campaigns](../qualification/evidence/4837ebb-endurance/README.md)
completed with verified duration, integrity, ownership and cleanup accounting on
2026-12-10. Interrupted stream/DAQ attempts remain separately recorded and do not
count toward the successful full replacement runs. The [freeze rules](../qualification/FREEZE.md)
remain in force. Native macOS/Windows, physical timing and independently installed
Aeolus/Ouroboros integrated acceptance remain outside these completed checks.

The [actual Aeolus package fixture](../qualification/integration/aeolus/evidence/RESULT.md)
subsequently passed six finite comparison runs using extracted SDKs, with exact
RPC accounting, one thread/process and no periodic polling fallback. Its retained
queue/copy/timer/wake/context-switch observations are scoped evidence; they do not
close the missing Ouroboros/all-three acceptance gate or the dependency-owner
review questions. Publication remains disabled.

## Historical preparation evidence (2026-12-10)

- `python3 -m unittest discover -s tools/test -p test_release_gate.py -v` passed
  10 focused tests with rejection subcases for wrong repository/event/state/SHA,
  wrong workflow, unmerged/wrong-base PR, missing CI/PR, duplicate/draft release,
  version regression, malformed SemVer and unauthorized dispatch. API responses
  are fixtures; these tests do not claim a real GitHub workflow run.
- Bash syntax, Python compilation, YAML 1.2 parsing and `git diff --check` passed.
- The actual package command succeeded against committed revision
  `8daa5aed77a0ed1e6d6b67114471dd2897c44fa1` (root version `2.0.0`), including
  all nine core/C99 tests and an independently extracted installed consumer.
  Output was `/tmp/aether-release-package-2.0.0`; all three checksum entries
  passed. The SDK contains both `libaether_core.a` and `libaether_wire.a` and
  their CMake packages. This qualifies local Linux package mechanics at this
  revision, not final integration or the later CI/release-tool commit. The
  current local package inventory is qualified by the later retained runs above;
  hosted CI still has not executed.
- No API eligibility query, workflow dispatch, release, tag, push, environment
  configuration or protection-rule change was performed.

## Primary documentation consulted

GitHub documents the privileges and default-branch behavior of
[`workflow_run`](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#workflow_run),
[workflow-run API filters](https://docs.github.com/en/rest/actions/workflow-runs),
[commit-associated PR queries](https://docs.github.com/en/rest/commits/commits#list-pull-requests-associated-with-a-commit),
[full pull-request records](https://docs.github.com/en/rest/pulls/pulls#get-a-pull-request),
[release creation and tags](https://docs.github.com/en/rest/releases/releases),
and [environment protections and plan limits](https://docs.github.com/en/actions/how-tos/deploy/configure-and-manage-deployments/manage-environments).
These informed the prepared workflow; remote behavior remains to be qualified
when the owner authorizes activation.

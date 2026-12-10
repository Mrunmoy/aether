# Contributing

Read [the coding standard](docs/CODING_STANDARD.md) and the applicable public API
contracts before changing ownership or lifecycle behavior. Portable development
uses the independently selectable core while hosted APIs are migrated.

Run `tools/build.sh debug`, `tools/build.sh release`, and the applicable sanitizer
and compiler checks. `tools/build.sh consume` installs, archives and extracts the
core package, then builds a standalone consumer. `tools/build.sh help` describes
the currently implemented operations; this is not yet full release qualification.
Run `python3 build.py -t` for changes touching the legacy hosted runtime or IDL.
Native IPC tests require local sockets and shared-memory permissions.

Keep commits behavior-focused. PRs describe the problem, changed contract,
protocol or generator impact, exact validation commands and remaining limits.
Do not modify ecosystem dependencies to make an adapter pass. Integration with
Aeolus and Ouroboros must consume independently installed qualified packages.

Publication is a separate owner-authorized action. Development checks and local
packages do not authorize a push, tag or release.

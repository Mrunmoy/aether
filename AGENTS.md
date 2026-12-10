# Repository guidelines

Read `docs/CODING_STANDARD.md`, `CONTRIBUTING.md` and module contracts before
changing the portable runtime. New core code uses C++20, snake_case, Allman
braces, four spaces, `m_` members and `k_` constants. Preserve legacy file style
for narrow corrections during migration. C99 firmware stays independently C99.

`core/` is the dependency-free communication foundation. `inc/` and `src/`
currently contain the legacy hosted implementation. `tools/ipcgen/` contains the
IDL compiler and pytest suite; `test/` contains hosted Google Test coverage.

Use `tools/build.sh help` for current portable/native checks. Runtime and IDL
changes must also pass `python3 build.py -t`; default builds need no ecosystem
submodules. The explicit migration baseline is separate from these SDKs. Do not silently
skip required tests or represent a model as actual platform execution.

Core storage is caller-owned, bounded and allocation-free. No exceptions, RTTI,
mandatory OS integration, background threads or blocking locks. Every public
contract states ownership, lifetime, concurrency and error effects. Test
capacity-one operation, rejected mutations and lifecycle transitions.

Keep development local until publication is explicitly authorized. Preserve
published history and tags. Do not modify ecosystem repositories or consume
uncommitted dependency implementations. Actual Aeolus and Ouroboros acceptance
requires independently installed, qualified public packages, as specified in
`docs/ENGINEERING_STATUS.md`.

Keep behavior-focused local commits and record exact qualification commands and
limitations in the engineering journal. Public artifacts retain legitimate
attribution and contain no agent/session signatures.

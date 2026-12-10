# Repository guidelines

Read `docs/CODING_STANDARD.md`, `CONTRIBUTING.md` and module contracts before
changing the portable runtime. New core code uses C++20, snake_case, Allman
braces, four spaces, `m_` members and `k_` constants. C99 firmware stays independently C99.

`core/` is the independent communication foundation. `transports/` contains
optional native/stream adapters and the hosted C interface. `tools/ipcgen/` contains
the portable IDL compiler and pytest suite; `tools/aether_stream/` supplies Python
progress. Module-local tests and `qualification/` exercise public APIs.

Use `tools/build.sh help` for current portable/native checks. Runtime and IDL
changes must also pass `python3 build.py -t`; default builds need no ecosystem
submodules. The old runtime is retained in Git history only. Do not silently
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

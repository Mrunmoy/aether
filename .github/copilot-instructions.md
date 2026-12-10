# Repository guidance

Follow `AGENTS.md`, `CONTRIBUTING.md` and `docs/CODING_STANDARD.md`.
The independently selectable runtime lives in `core/`, `protocol/`,
`aether-lite/portable/` and `transports/`; generated contracts and Python progress
live under `tools/`. Old 1.x runtime classes and emitters are retired.

Keep storage bounded and caller-owned. Preserve explicit progress, lifetime,
publication-versus-wake outcomes and independent subscription backpressure.
Core code has no heap, exceptions, RTTI or implicit receiver thread. Hosted Python
may allocate, but retained protocol buffers and work budgets stay explicit.

Use `python3 build.py -t` and the module/platform checks documented by
`tools/build.sh help`. Default builds require no dependency submodules.
Report exact execution evidence and unavailable platforms; do not equate emulator
or compatibility execution with native hardware qualification.

No dependency repository modifications, push, tag or publication are authorized
by local qualification. Final integration consumes completed qualified installed
Aeolus/Ouroboros APIs, as described in `docs/INTEGRATED_ACCEPTANCE.md`.

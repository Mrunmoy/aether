# Aether coding standard

New portable components use C++20, four-space indentation, Allman braces and
100-column lines. Types, methods, variables, namespaces and files use snake_case;
members use `m_`, constants use `k_`. The root formatting and analysis files derive
from the committed Charon conventions. C99 firmware remains independently C99. The current formatting pass used
clang-format 23.1.0; `tools/build.sh format` checks all tracked C/C++ sources.

The foundational core has no allocating operations, exceptions, RTTI, native OS
calls, background workers or blocking locks. Storage and callback contexts belong
to the caller. Mark result-returning operations `[[nodiscard]]`; handle failures
at their boundary. Never discard a return value to hide an error.

Public declarations document storage lifetime, supported concurrency, callback
reentrancy, operation bounds and failure effects. Prefer composition and narrow
injected functions over unnecessary inheritance. Comments explain constraints
and decisions, rather than repeat the statements they accompany.

Validate lengths and arithmetic before modifying visible state. Local-memory
representations are not wire formats. Serialized formats require fixed widths,
explicit byte order and independent conformance vectors. Native authorization
and shared-memory mapping remain platform responsibilities.

Tests retain checks in Release builds. Each module needs boundary, rejection,
lifecycle and resource-accounting coverage appropriate to its contract. Report
unsupported platform execution explicitly; compiling a host model is not RTOS
or MCU qualification. Preserve existing attribution and licence notices.

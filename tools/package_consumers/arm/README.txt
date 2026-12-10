Installed ARM SDK consumer fixtures

CMake resolves only installed aether_wire/aether_lite_core and, for the C++
variant, aether_core. It does not add source-library subdirectories or rely on
repository include paths. C_ONLY configures LANGUAGES C and links the C99
wire/service consumer; the C++ variant adds a bounded channel/RPC exchange.

All state is caller-owned. The C service consumes one-byte fragments, echoes
one byte in a correlated response, drains TX, unregisters and shuts down. The
C++ consumer completes and collects one RPC, shuts down and drains its channel.
Startup and minimal byte operations derive from Aether protocol bare-metal
fixtures. No heap, libc, scheduler, native IPC, device or dependency adapter is
provided. libgcc integer helpers can be linked. M0 semihost execution is bounded
by the packaging runner. Other architecture builds are compile/link probes,
not qualified hardware startup images. See doc/ARM_SDK.md for exact commands.

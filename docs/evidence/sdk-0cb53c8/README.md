# Five-SDK reproducibility observation

Two clean package runs at exact revision
`0cb53c81b1674982998cc693d07759826958f97e` produced byte-identical source,
core/wire, C99 lite, standalone shared-memory, Linux IPC and IDL archives,
provenance and checksums. Each run compiled and executed independently extracted
consumers, including generated C++ and Python clients against the C99 server.
The shared-memory SDK contained no core or wire library.

The retained JSON records exact file hashes and sizes. Original build logs and
archives remain in the temporary paths recorded by the comparison; those local
paths are not portable artifact links. This qualifies the recorded Linux build
and packaging mechanics, not final release acceptance or universal reproducibility.
New adapters and later runtime changes require another package qualification at
the frozen candidate revision.

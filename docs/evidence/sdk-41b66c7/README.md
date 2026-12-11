# Optional transport SDK qualification

Two clean selected-package runs at exact commit
41b66c7fcba33787249ea3571cdef17cb0121dd9 produced byte-identical source,
byte-stream and hosted-development archives plus provenance/checksums.
Both archives were independently extracted before consumer execution.

The byte-stream archive contains core/wire/byte-stream libraries and the Linux
serial-device header, with no C99 lite runtime dependency. The committed serial
PTY test also compiled and passed against this extracted SDK alone.

The hosted-development archive is explicitly Linux POSIX development evidence.
Its manifest records development_only=true and native macOS/Windows qualification
false. It does not establish native qualification for either target.

The archived JSON records exact digests and the original local output paths.
Repeat packaging at feature freeze; these results do not cover later changes.

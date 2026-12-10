"""
CLI entry point for ipcgen.

Usage:
    python3 tools/ipcgen example/DeviceMonitor.idl --outdir example/gen
    python3 tools/ipcgen example/DeviceMonitor.idl --outdir example/gen --backend c_api
"""

import argparse
import os

from .lexer import tokenize
from .parser import Parser
from .emitter import emit_server_h, emit_server_cpp, emit_client_h, emit_client_cpp, emit_types_h
from .c_api_emitter import (emit_c_api_server_h, emit_c_api_server_cpp,
                            emit_c_api_client_h, emit_c_api_client_cpp)
from .python_emitter import emit_python_client
from .aether_lite_emitter import emit_aether_lite_h, emit_aether_lite_c
from .types import fnv1a_32
from .core_schema import validate_core_schema, emit_core_manifest
from .core_emitter import emit_core_header
from .core_parser import CoreParser
from .core_c_emitter import emit_core_c
from .core_python_emitter import emit_core_python


def main():
    parser = argparse.ArgumentParser(description="aether IDL code generator")
    parser.add_argument("idl", help="Input .idl file")
    parser.add_argument("--outdir", required=True, help="Output directory")
    parser.add_argument("--backend", choices=["cpp", "c_api", "python", "aether_lite", "core_cpp", "core_c", "core_python"],
                        default="cpp",
                        help="Code generation backend: 'cpp' (default) uses "
                             "ServiceBase/ClientBase (source build); 'c_api' "
                             "generates wrappers using aether_ipc.h (SDK); "
                             "'python' generates a typed Python client module; "
                             "'aether_lite' generates C99 dispatch tables for "
                             "bare-metal MCU firmware; 'core_cpp' generates "
                             "allocation-free C++20 codecs and async core bindings; "
                             "core_c emits portable C99 codecs/registrations and "
                             "core_python emits a hosted portable wire client")
    parser.add_argument("--service-id", type=lambda value: int(value, 0),
                        help="Explicit stable uint32 service identity (required for portable core backends)")
    parser.add_argument("--schema-version", type=lambda value: int(value, 0),
                        help="Exact-match uint16 schema version (required for portable core backends)")
    args = parser.parse_args()
    if args.backend in ("core_cpp", "core_c", "core_python"):
        if args.service_id is None or args.schema_version is None:
            parser.error(f"{args.backend} requires --service-id and --schema-version")
    elif args.service_id is not None or args.schema_version is not None:
        parser.error("--service-id and --schema-version require --backend core_cpp, core_c, or core_python")

    with open(args.idl) as f:
        text = f.read()

    tokens = tokenize(text)
    if args.backend in ("core_cpp", "core_c", "core_python"):
        try:
            idl = CoreParser(tokens).parse()
        except SyntaxError as error:
            parser.error(str(error))
    else:
        idl = Parser(tokens).parse()

    name = idl.service_name

    if args.backend in ("core_cpp", "core_c", "core_python"):
        try:
            schema = validate_core_schema(idl, args.service_id, args.schema_version)
            files = [(args.outdir, f"{schema.service_name}_schema.json", emit_core_manifest(schema))]
            if args.backend == "core_cpp":
                files.append((args.outdir, f"{schema.service_name}_core.hpp", emit_core_header(schema)))
            elif args.backend == "core_c":
                header, source = emit_core_c(schema)
                files.extend([(args.outdir, f"{schema.service_name}_core.h", header),
                              (args.outdir, f"{schema.service_name}_core.c", source)])
            else:
                files.append((args.outdir, f"{schema.service_name}_core.py", emit_core_python(schema)))
        except ValueError as error:
            parser.error(str(error))
        os.makedirs(args.outdir, exist_ok=True)
    elif args.backend == "aether_lite":
        # Flat output: {ServiceName}.h and {ServiceName}.c in outdir.
        os.makedirs(args.outdir, exist_ok=True)

        files = [
            (args.outdir, f"{name}.h", emit_aether_lite_h(idl)),
            (args.outdir, f"{name}.c", emit_aether_lite_c(idl)),
        ]
    else:
        server_dir = os.path.join(args.outdir, "server")
        client_dir = os.path.join(args.outdir, "client")
        os.makedirs(server_dir, exist_ok=True)
        os.makedirs(client_dir, exist_ok=True)

        files = []

        if args.backend == "python":
            files.append((client_dir, f"{name}.py", emit_python_client(idl)))
        else:
            if idl.enums or idl.structs:
                files.append((args.outdir, f"{name}Types.h", emit_types_h(idl)))

            if args.backend == "c_api":
                files.extend([
                    (server_dir, f"{name}.h",   emit_c_api_server_h(idl)),
                    (server_dir, f"{name}.cpp", emit_c_api_server_cpp(idl)),
                    (client_dir, f"{name}.h",   emit_c_api_client_h(idl)),
                    (client_dir, f"{name}.cpp", emit_c_api_client_cpp(idl)),
                ])
            else:
                files.extend([
                    (server_dir, f"{name}.h",   emit_server_h(idl)),
                    (server_dir, f"{name}.cpp", emit_server_cpp(idl)),
                    (client_dir, f"{name}.h",   emit_client_h(idl)),
                    (client_dir, f"{name}.cpp", emit_client_cpp(idl)),
                ])

    for directory, filename, content in files:
        path = os.path.join(directory, filename)
        with open(path, "w") as f:
            f.write(content)
        print(f"  wrote {path}")

    backend_label = f", backend={args.backend}" if args.backend != "cpp" else ""
    service_id = args.service_id if args.backend in ("core_cpp", "core_c", "core_python") else fnv1a_32(name)
    print(f"\nGenerated {len(files)} files for service '{name}' "
          f"(serviceId=0x{service_id:08x}{backend_label})")


if __name__ == "__main__":
    main()

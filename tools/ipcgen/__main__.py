"""Aether 2.0 portable IDL generation; explicit service and schema identities."""
import argparse
from pathlib import Path

from .lexer import tokenize
from .core_parser import CoreParser
from .core_schema import validate_core_schema, emit_core_manifest
from .core_emitter import emit_core_header
from .core_c_emitter import emit_core_c
from .core_python_emitter import emit_core_python


def main():
    parser = argparse.ArgumentParser(
        description="Aether 2.0 bounded portable IDL generator",
        epilog="Legacy cpp/c_api/python/aether_lite backends were removed in 2.0; see doc/MIGRATION_IDL_2.md.")
    parser.add_argument("idl", help="Input .idl file")
    parser.add_argument("--outdir", required=True, help="Output directory")
    parser.add_argument("--backend", choices=["core_cpp", "core_c", "core_python"],
                        default="core_cpp", help="Output: C++20 (default), C99, or hosted Python")
    parser.add_argument("--service-id", type=lambda value: int(value, 0),
                        help="Required explicit nonzero uint32 routing identity")
    parser.add_argument("--schema-version", type=lambda value: int(value, 0),
                        help="Required exact-match nonzero uint16 schema version")
    args = parser.parse_args()
    if args.service_id is None or args.schema_version is None:
        parser.error(f"{args.backend} requires --service-id and --schema-version")
    try:
        idl = CoreParser(tokenize(Path(args.idl).read_text(encoding="utf-8"))).parse()
        schema = validate_core_schema(idl, args.service_id, args.schema_version)
        files = [(f"{schema.service_name}_schema.json", emit_core_manifest(schema))]
        if args.backend == "core_cpp":
            files.append((f"{schema.service_name}_core.hpp", emit_core_header(schema)))
        elif args.backend == "core_c":
            header, source = emit_core_c(schema)
            files.extend([(f"{schema.service_name}_core.h", header),
                          (f"{schema.service_name}_core.c", source)])
        else:
            files.append((f"{schema.service_name}_core.py", emit_core_python(schema)))
    except (SyntaxError, ValueError, OSError) as error:
        parser.error(str(error))
    output = Path(args.outdir)
    output.mkdir(parents=True, exist_ok=True)
    for filename, content in files:
        path = output / filename
        path.write_text(content, encoding="utf-8")
        print(f"  wrote {path}")
    print(f"\nGenerated {len(files)} files for service '{schema.service_name}' "
          f"(serviceId=0x{schema.service_id:08x}, backend={args.backend})")


if __name__ == "__main__":
    main()

"""Compile and execute generated C++20 bindings rather than only matching text."""

import json
from pathlib import Path
import subprocess
import sys

from ipcgen.core_schema import validate_core_schema
from ipcgen.core_emitter import emit_core_header
from .conftest import parse
from .core_build import build_generated, command


ROOT = Path(__file__).resolve().parents[3]
FIXTURES = Path(__file__).parent / "fixtures" / "core"


def run_cli(source, output, *arguments):
    return subprocess.run(
        [sys.executable, "-m", "ipcgen", str(source), "--outdir", str(output), *arguments],
        cwd=ROOT / "tools", text=True, capture_output=True, timeout=30)


def test_cli_default_portable_backend_and_validation(tmp_path):
    output = tmp_path / "portable"
    result = run_cli(FIXTURES / "sensor.idl", output, "--service-id", "0x2a", "--schema-version", "3")
    assert result.returncode == 0, result.stderr
    assert sorted(p.name for p in output.iterdir()) == ["sensor_core.hpp", "sensor_schema.json"]
    assert json.loads((output / "sensor_schema.json").read_text())["service_id"] == 42
    first = (output / "sensor_core.hpp").read_bytes()
    repeated = run_cli(FIXTURES / "sensor.idl", output, "--backend", "core_cpp",
                       "--service-id", "42", "--schema-version", "3")
    assert repeated.returncode == 0, repeated.stderr
    assert (output / "sensor_core.hpp").read_bytes() == first
    missing = tmp_path / "missing"
    result = run_cli(FIXTURES / "sensor.idl", missing, "--backend", "core_cpp")
    assert result.returncode != 0 and "requires --service-id" in result.stderr
    assert not missing.exists()
    result = run_cli(FIXTURES / "sensor.idl", missing, "--backend", "cpp", "--service-id", "42")
    assert result.returncode != 0 and "invalid choice" in result.stderr
    assert not missing.exists()
    unsupported = tmp_path / "unsupported.idl"
    unsupported.write_text("service Foo {[method=1] int Read([in] string[max=4] value);};")
    result = run_cli(unsupported, missing, "--backend", "core_cpp", "--service-id", "1", "--schema-version", "1")
    assert result.returncode != 0 and "text requires string[N]" in result.stderr
    assert not missing.exists()


def test_generated_code_executes_with_allocation_interception(tmp_path):
    schema = validate_core_schema(parse((FIXTURES / "sensor.idl").read_text()), 42, 3)
    (tmp_path / "sensor_core.hpp").write_text(emit_core_header(schema))
    shadow_schema = validate_core_schema(parse("""
        struct Reader { uint8 value; };
        struct Writer { Reader reader; };
        struct Core { Writer writer; };
        service Core {[method=1] int Copy([in] Core core, [out] Reader reader);};
    """), 43, 1)
    (tmp_path / "core_core.hpp").write_text(emit_core_header(shadow_schema))
    (tmp_path / "shadow.cpp").write_text('#include "core_core.hpp"\n')
    executable = build_generated(tmp_path, "sensor")("generated-core-test")
    executed = command([executable], timeout=30)
    assert "generated core_cpp codecs and async bindings passed" in executed.stdout


def test_removed_backends_fail_before_output(tmp_path):
    for backend in ("cpp", "c_api", "python", "aether_lite"):
        result = run_cli(FIXTURES / "sensor.idl", tmp_path / backend, "--backend", backend,
                         "--service-id", "42", "--schema-version", "3")
        assert result.returncode != 0 and "invalid choice" in result.stderr
        assert not (tmp_path / backend).exists()


def test_all_backends_require_explicit_nonzero_identities(tmp_path):
    for backend in ("core_cpp", "core_c", "core_python"):
        for flags in ((), ("--service-id", "42"), ("--schema-version", "3"),
                      ("--service-id", "0", "--schema-version", "3"),
                      ("--service-id", "42", "--schema-version", "0")):
            result = run_cli(FIXTURES / "sensor.idl", tmp_path / backend,
                             "--backend", backend, *flags)
            assert result.returncode != 0
            assert not (tmp_path / backend).exists()

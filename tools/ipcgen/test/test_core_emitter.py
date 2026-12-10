"""Compile and execute generated C++20 bindings rather than only matching text."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

from ipcgen.core_schema import validate_core_schema
from ipcgen.core_emitter import emit_core_header
from .conftest import parse


ROOT = Path(__file__).resolve().parents[3]
FIXTURES = Path(__file__).parent / "fixtures" / "core"


def run_cli(source, output, *arguments):
    return subprocess.run(
        [sys.executable, "-m", "ipcgen", str(source), "--outdir", str(output), *arguments],
        cwd=ROOT / "tools", text=True, capture_output=True, timeout=30)


def test_cli_additive_backend_and_validation(tmp_path):
    output = tmp_path / "portable"
    result = run_cli(FIXTURES / "sensor.idl", output, "--backend", "core_cpp",
                     "--service-id", "0x2a", "--schema-version", "3")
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
    assert result.returncode != 0 and "require --backend core_cpp" in result.stderr
    assert not missing.exists()
    unsupported = tmp_path / "unsupported.idl"
    unsupported.write_text("service Foo {[method=1] int Read([in] float32 value);};")
    result = run_cli(unsupported, missing, "--backend", "core_cpp", "--service-id", "1", "--schema-version", "1")
    assert result.returncode != 0 and "unsupported field type" in result.stderr
    assert not missing.exists()


def test_generated_code_executes_with_allocation_interception(tmp_path):
    compiler_name = os.environ.get("CXX", "g++")
    compiler = shutil.which(compiler_name)
    assert compiler is not None, f"Required C++20 compiler unavailable: {compiler_name}"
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
    executable = tmp_path / "generated-core-test"
    command = [compiler, "-std=c++20", "-O2", "-DNDEBUG", "-Wall", "-Wextra", "-Wpedantic",
               "-Wconversion", "-Wsign-conversion", "-Wshadow", "-Werror", "-fno-exceptions", "-fno-rtti",
               "-I", str(ROOT / "core/include"), "-I", str(tmp_path), str(FIXTURES / "exercise.cpp"),
               str(tmp_path / "shadow.cpp"),
               str(ROOT / "core/src/channel.cpp"), str(ROOT / "core/src/sender.cpp"), str(ROOT / "core/src/rpc.cpp")]
    if sys.platform.startswith("linux"):
        command += [str(ROOT / "core/tests/allocation_guard.cpp")]
        command += [f"-Wl,--wrap={name}" for name in
                    ("malloc", "calloc", "realloc", "free", "aligned_alloc", "posix_memalign")]
    command += ["-o", str(executable)]
    compiled = subprocess.run(command, text=True, capture_output=True, timeout=60)
    assert compiled.returncode == 0, compiled.stdout + compiled.stderr
    executed = subprocess.run([str(executable)], text=True, capture_output=True, timeout=30)
    assert executed.returncode == 0, executed.stdout + executed.stderr
    assert "generated core_cpp codecs and async bindings passed" in executed.stdout

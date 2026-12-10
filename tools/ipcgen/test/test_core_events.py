"""Portable-only bounded sequences and caller-routed typed event contracts."""
import json
import os
import shutil
import subprocess
import sys

import pytest

from ipcgen.core_parser import CoreParser
from ipcgen.core_schema import validate_core_schema, emit_core_manifest
from ipcgen.core_emitter import emit_core_header
from ipcgen.lexer import tokenize
from .conftest import parse
from .test_core_emitter import ROOT, FIXTURES, run_cli


def portable(text):
    return CoreParser(tokenize(text)).parse()


def test_variable_layout_and_routes():
    text = (FIXTURES / "events.idl").read_text()
    schema = validate_core_schema(portable(text), 42, 3)
    assert schema.sizes["Batch"] == 8 and schema.minimum_sizes["Batch"] == 2
    assert schema.sizes["Nested"] == 16 and schema.minimum_sizes["Nested"] == 4
    assert schema.methods[0].request_size == 14 and schema.methods[0].request_minimum == 8
    doc = json.loads(emit_core_manifest(schema))
    assert doc["notifications"][0]["contract_id"] == 100
    assert doc["topics"][0]["contract_id"] == 200
    assert emit_core_header(schema) == emit_core_header(schema)
    with pytest.raises(SyntaxError):
        parse(text)  # Legacy grammar and semantics remain unchanged.


@pytest.mark.parametrize("text,message", [
    ("service T {[method=1] int X([in] uint8[max=0] x);};", "bound"),
    ("service T {[method=1] int X([in] uint8[max=65] x);};", "sequence bound"),
    ("service T {[method=1] int X([in] uint8[max=41] x);};", "RPC capacities"),
    ("service T {}; topics T {[topic=42] void X();};", "routing contract"),
    ("service T {}; topics T {[topic=0] void X();};", "topic ID"),
    ("service T {}; topics T {[topic=2] void X([out] uint8 x);};", "must be"),
    ("service T {}; topics Other {[topic=2] void X();};", "mismatch"),
    ("service T {}; topics T {[topic=2] void X(); [topic=2] void Y();};", "duplicate"),
    ("service T {}; notifications T {[notify=2] void X();}; topics T {[topic=2] void Y();};", "routing contract"),
    ("service T {}; topics T {[topic=2] void X([in] uint8[max=57] x);};", "64 bytes"),
    ("struct DataEvent {uint8 x;}; service T {}; topics T {[topic=2] void Data();};", "collision"),
    ("service T {}; topics T {}; topics T {};", "duplicate"),
])
def test_invalid_portable_schemas(text, message):
    with pytest.raises((ValueError, SyntaxError), match=message):
        validate_core_schema(portable(text), 42, 3)


def test_generated_variable_events_execute(tmp_path):
    result = run_cli(FIXTURES / "events.idl", tmp_path, "--backend", "core_cpp",
                     "--service-id", "42", "--schema-version", "3")
    assert result.returncode == 0, result.stderr
    compiler = shutil.which(os.environ.get("CXX", "g++"))
    assert compiler
    command = [compiler, "-std=c++20", "-O2", "-DNDEBUG", "-Wall", "-Wextra", "-Wpedantic",
               "-Wconversion", "-Wsign-conversion", "-Wshadow", "-Werror", "-fno-exceptions", "-fno-rtti",
               "-I", str(ROOT / "core/include"), "-I", str(tmp_path), str(FIXTURES / "events.cpp")]
    command += [str(ROOT / f"core/src/{source}.cpp") for source in
                ("channel", "sender", "rpc", "ownership", "pubsub")]
    if sys.platform.startswith("linux"):
        command += [str(ROOT / "core/tests/allocation_guard.cpp")]
        command += [f"-Wl,--wrap={name}" for name in
                    ("malloc", "calloc", "realloc", "free", "aligned_alloc", "posix_memalign")]
    executable = tmp_path / "events-test"
    command += ["-o", str(executable)]
    compiled = subprocess.run(command, capture_output=True, text=True, timeout=60)
    assert compiled.returncode == 0, compiled.stderr
    executed = subprocess.run([str(executable)], capture_output=True, text=True, timeout=30)
    assert executed.returncode == 0, executed.stderr
    assert "bounded events passed" in executed.stdout


def test_exact_event_and_sequence_limits():
    schema = validate_core_schema(portable("""
        service T {[method=1] int X([in] uint8[max=40] a, [out] uint8[max=36] b);};
        topics T {[topic=2] void X([in] uint8[max=56] data);};
    """), 42, 3)
    assert schema.methods[0].request_size == 48
    assert schema.methods[0].response_size == 44
    assert schema.topics[0].size == 64 and schema.topics[0].minimum == 8

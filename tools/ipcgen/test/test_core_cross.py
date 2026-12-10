"""Actual generated Python/C++ clients exchange portable frames with generated C99 handlers."""
import importlib.util
from pathlib import Path
import subprocess
import sys

import pytest

from ipcgen.core_c_emitter import emit_core_c
from ipcgen.core_schema import validate_core_schema
from .test_core_events import portable
from .test_core_emitter import ROOT, FIXTURES, run_cli


def command(args):
    result = subprocess.run([str(x) for x in args], capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, result.stdout + result.stderr
    return result


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[path.stem] = module
    spec.loader.exec_module(module)
    return module


@pytest.fixture(scope="module")
def cross(tmp_path_factory):
    directory = tmp_path_factory.mktemp("portable-cross")
    for fixture in ("events", "sensor"):
        for backend in ("core_cpp", "core_c", "core_python"):
            result = run_cli(FIXTURES / f"{fixture}.idl", directory, "--backend", backend,
                             "--service-id", "42", "--schema-version", "3")
            assert result.returncode == 0, result.stderr
    warnings = ["-O2", "-DNDEBUG", "-Wall", "-Wextra", "-Wpedantic", "-Wconversion", "-Wsign-conversion", "-Wshadow", "-Werror"]
    includes = [argument for path in (directory, FIXTURES, ROOT / "core/include", ROOT / "protocol/include", ROOT / "aether-lite/portable/include") for argument in ("-I", str(path))]
    sources = [directory / "telemetry_core.c", directory / "sensor_core.c", FIXTURES / "cross_service.c",
               ROOT / "aether-lite/portable/src/lite.c"]
    sources += [ROOT / f"protocol/src/{name}.c" for name in ("wire", "stream", "negotiation")]
    objects = []
    for index, source in enumerate(sources):
        target = directory / f"c{index}.o"
        command(["gcc", "-std=c99", *warnings, *includes, "-c", source, "-o", target])
        objects.append(target)
    service = directory / "service"
    command(["gcc", "-std=c99", *warnings, *includes, FIXTURES / "cross_main.c", *objects, "-o", service])
    cpp = directory / "cross-cpp"
    cpp_sources = [ROOT / f"core/src/{name}.cpp" for name in ("channel", "sender", "rpc", "stream_rpc", "stream", "wire")]
    guard = [ROOT / "core/tests/allocation_guard.cpp"] + [f"-Wl,--wrap={n}" for n in ("malloc", "calloc", "realloc", "free", "aligned_alloc", "posix_memalign")] if sys.platform.startswith("linux") else []
    command(["g++", "-std=c++20", "-fno-exceptions", "-fno-rtti", *warnings, *includes,
             FIXTURES / "cross_cpp.cpp", *cpp_sources, *objects, *guard, "-o", cpp])
    return directory, service, cpp, load(directory / "telemetry_core.py")


def test_generated_cpp_c_service(cross):
    assert "interoperability passed" in command([cross[2]]).stdout


def test_generated_python_c_service(cross):
    _, service, _, api = cross
    client = api.Client(77, capacity=2)
    process = subprocess.Popen([str(service)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    def exchange(frame):
        process.stdin.write(frame.hex() + "\n")
        process.stdin.flush()
        result = process.stdout.readline()
        assert result, process.stderr.read()
        return bytes.fromhex(result.strip())
    try:
        assert client.accept_frame(exchange(client.negotiate())) == "negotiated"
        value = {"value": {"samples": [0x1234, 9]}}
        assert api.encode_exchange_request(value).hex() == "030007000000020034120900"
        first, frame = client.submit_exchange(value)
        response = exchange(frame)
        # Pending slots retain completed responses until collected; out-of-order delivery.
        second, frame = client.submit_exchange({"value": {"samples": []}})
        second_response = exchange(frame)
        client.accept_frame(second_response)
        with pytest.raises(api.CodecError, match="capacity"):
            client.submit_exchange(value)
        client.accept_frame(response)
        with pytest.raises(api.CodecError, match="duplicate"):
            client.accept_frame(response)
        completed = client.collect(first)
        assert completed.state == "completed" and completed.remote_status == 7
        assert completed.value == {"result": {"samples": [0x1235, 10]}}
        assert client.collect(second).value == {"result": {"samples": []}}
        event = client.send_ready({"value": {"samples": [99]}})
        assert client.accept_frame(exchange(event)) == ("ready", {"value": {"samples": [99]}})
    finally:
        process.stdin.close()
        assert process.wait(timeout=10) == 0, process.stderr.read()


def ready_client(api, capacity=2):
    client = api.Client(77, capacity)
    offer = api.decode_frame(client.negotiate())
    ack = bytes.fromhex("00000000010000004000000000000000")
    client.accept_frame(api.encode_frame(4, 77, offer[2], 0, ack))
    return client


def test_python_lifecycle_and_rejections(cross):
    api = cross[3]
    client = ready_client(api)
    a, frame = client.submit_exchange({"value": {"samples": []}}, deadline=10)
    b, _ = client.submit_exchange({"value": {"samples": [1]}})
    client.expire(10)
    client.cancel(b)
    assert client.collect(a).state == "timed_out"
    assert client.collect(b).state == "cancelled"
    with pytest.raises(api.CodecError, match="backward"):
        client.expire(9)
    with pytest.raises(api.CodecError, match="unknown"):
        client.accept_frame(api.encode_frame(4, 77, a.correlation, 42, b"\0" * 4))
    a, _ = client.submit_exchange({"value": {"samples": []}})
    with pytest.raises(api.CodecError, match="stale"):
        client.accept_frame(api.encode_frame(4, 78, a.correlation, 42, b"\0" * 4))
    assert client.poll(a).state == "pending"
    client.accept_frame(api.encode_frame(4, 77, a.correlation, 42, bytes.fromhex("02000080")))
    failure = client.collect(a)
    assert failure.state == "remote_failure" and failure.remote_status == 0x80000002
    a, _ = client.submit_exchange({"value": {"samples": []}})
    client.accept_frame(api.encode_frame(4, 77, a.correlation, 42, b"\0" * 5))
    assert client.collect(a).state == "malformed"
    a, _ = client.submit_exchange({"value": {"samples": []}})
    client.shutdown("transport_failure")
    assert client.collect(a).state == "transport_failure"
    with pytest.raises(api.CodecError, match="available"):
        client.submit_exchange({"value": {"samples": []}})
    client = ready_client(api)
    before = client._next
    with pytest.raises(api.CodecError, match="count"):
        client.submit_exchange({"value": {"samples": [1, 2, 3, 4]}})
    assert client._next == before
    client._next = 2**64
    with pytest.raises(api.CodecError, match="exhausted"):
        client.submit_exchange({"value": {"samples": []}})
    for malformed in (b"", bytes.fromhex("0300070000000400"), api.encode_exchange_request({"value": {"samples": []}}) + b"\0"):
        with pytest.raises(api.CodecError):
            api.decode_exchange_request(malformed)
    corrupt = bytearray(frame)
    corrupt[-1] ^= 1
    with pytest.raises(api.CodecError, match="integrity"):
        api.decode_frame(corrupt)


@pytest.mark.parametrize("text", [
    "enum Service {Id=1,}; service T {};",
    "service T {}; notifications T {[notify=9] void Service();};",
    "service T {[method=1] int Context();};",
    "service T {[method=1] int Ready();}; notifications T {[notify=9] void Ready();};",
    "struct RegisterReady {uint8 x;}; service T {}; notifications T {[notify=9] void Ready();};",
])
def test_c_identifier_collisions(text):
    with pytest.raises(ValueError, match="collision"):
        emit_core_c(validate_core_schema(portable(text), 42, 3))


def test_portable_backends_deterministic_and_empty(tmp_path):
    for source in ("service Empty {};", "service Empty {[method=1] int Ping();};"):
        fixture = tmp_path / "empty.idl"
        fixture.write_text(source)
        for backend, extension in (("core_c", "c"), ("core_python", "py")):
            first = run_cli(fixture, tmp_path, "--backend", backend, "--service-id", "42", "--schema-version", "3")
            assert first.returncode == 0, first.stderr
            path = tmp_path / f"empty_core.{extension}"
            before = path.read_bytes()
            second = run_cli(fixture, tmp_path, "--backend", backend, "--service-id", "42", "--schema-version", "3")
            assert second.returncode == 0 and path.read_bytes() == before
        command(["gcc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-Wpedantic", "-I", ROOT / "protocol/include", "-I", ROOT / "aether-lite/portable/include", "-c", tmp_path / "empty_core.c", "-o", tmp_path / "empty.o"])


def test_python_scalar_and_enum_bounds(cross):
    api = load(cross[0] / "sensor_core.py")
    assert api.encode_sample({"value": 0x1234, "delta": -2, "valid": True}).hex() == "3412feffffff01"
    assert api.decode_sample(bytes.fromhex("3412feffffff01")) == {"value": 0x1234, "delta": -2, "valid": True}
    for value in (65536, -1, True):
        with pytest.raises(api.CodecError):
            api.encode_sample({"value": value, "delta": -2, "valid": True})
    with pytest.raises(api.CodecError, match="enum"):
        api.encode_palette({"states": [0, 3]})
    with pytest.raises(api.CodecError, match="boolean"):
        api.decode_sample(bytes.fromhex("3412feffffff02"))
    with pytest.raises(api.CodecError, match="fields"):
        api.encode_sample({"value": 1, "delta": 2, "valid": True, "extra": 0})


def test_python_backend_name_collision(tmp_path):
    fixture = tmp_path / "bad.idl"
    fixture.write_text("struct Frame {uint8 value;}; service T {};")
    result = run_cli(fixture, tmp_path / "output", "--backend", "core_python", "--service-id", "42", "--schema-version", "3")
    assert result.returncode != 0 and "collision" in result.stderr
    assert not (tmp_path / "output").exists()


def test_c_reserved_field_rejected():
    with pytest.raises(ValueError, match="reserved"):
        emit_core_c(validate_core_schema(portable("struct X {uint8 restrict;}; service T {};"), 42, 3))

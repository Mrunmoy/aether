import importlib.util
import os
from pathlib import Path
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[3]
PACKAGE_PREFIX = os.environ.get("AETHER_STREAM_PACKAGE_PREFIX")
if PACKAGE_PREFIX:
    sys.path.insert(0, str(Path(PACKAGE_PREFIX) / "share/aether-stream/python"))
FIXTURES = Path(__file__).parent / "fixtures"


def run(command):
    result = subprocess.run([str(x) for x in command], cwd=ROOT, text=True, capture_output=True, timeout=60)
    assert result.returncode == 0, result.stdout + result.stderr
    return result


@pytest.fixture(scope="session")
def generated(tmp_path_factory):
    directory = tmp_path_factory.mktemp("stream-generated")
    launcher = os.environ.get("AETHER_STREAM_IPCGEN")
    generator = [sys.executable, launcher] if launcher else [sys.executable, "-m", "tools.ipcgen"]
    for backend in ("core_c", "core_python"):
        run([*generator, FIXTURES / "echo.idl", "--outdir", directory, "--backend", backend,
             "--service-id", "42", "--schema-version", "3"])
    spec = importlib.util.spec_from_file_location("stream_echo_core", directory / "echo_core.py")
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return directory, module


@pytest.fixture(scope="session")
def service(generated):
    directory, _ = generated
    build = directory / "build"
    args = ["cmake", "-S", FIXTURES, "-B", build, f"-DAETHER_ROOT={ROOT}",
            f"-DGENERATED_DIR={directory}", "-DCMAKE_BUILD_TYPE=Release"]
    if os.environ.get("AETHER_STREAM_SDK_PREFIX"):
        prefix = os.environ["AETHER_STREAM_SDK_PREFIX"]
        args.extend([f"-DAETHER_STREAM_SDK_PREFIX={prefix}", f"-DCMAKE_PREFIX_PATH={prefix}"])
    run(args)
    run(["cmake", "--build", build, "--parallel", "2"])
    return build / "stream_service"


@pytest.fixture(scope="session")
def stream_launcher(tmp_path_factory):
    if PACKAGE_PREFIX:
        launcher = Path(PACKAGE_PREFIX) / "bin/aether-stream.py"
        assert launcher.is_file()
        return launcher
    directory = tmp_path_factory.mktemp("stream-installed")
    run(["cmake", "-S", ROOT / "tools/aether_stream", "-B", directory / "build",
         f"-DCMAKE_INSTALL_PREFIX={directory / 'prefix'}"])
    run(["cmake", "--install", directory / "build"])
    return directory / "prefix/bin/aether-stream.py"

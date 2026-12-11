"""Required native generated-code qualification through CMake's compiler selection."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
FIXTURES = Path(__file__).parent / "fixtures" / "core"


def command(arguments, timeout=180):
    result = subprocess.run([str(value) for value in arguments], capture_output=True,
                            text=True, timeout=timeout)
    assert result.returncode == 0, result.stdout + result.stderr
    return result


def build_generated(directory, mode):
    """No missing-tool/compiler skip: CMake configuration/build failures fail tests.

    Honors standard CC/CXX and CMAKE_GENERATOR environment selection. Release
    configuration runs checks that remain active under NDEBUG. Multi-config paths
    are explicit, including Windows executable suffixes.
    """
    build = directory / ("build-" + mode)
    command(["cmake", "-S", FIXTURES / "host", "-B", build,
             f"-DAETHER_ROOT={ROOT.as_posix()}", f"-DGENERATED_DIR={directory.as_posix()}",
             f"-DCHECK_MODE={mode}", "-DCMAKE_BUILD_TYPE=Release"])
    command(["cmake", "--build", build, "--config", "Release", "--parallel", "2"])
    suffix = ".exe" if sys.platform == "win32" else ""
    return lambda name: build / "bin" / "Release" / (name + suffix)

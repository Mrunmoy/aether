#!/usr/bin/env python3
"""Portable build convenience. Canonical qualification operations: tools/build.sh."""
# SPDX-License-Identifier: MIT
import argparse
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent


def run(arguments, **kwargs):
    print(">>> " + " ".join(map(str, arguments)), flush=True)
    subprocess.run([str(item) for item in arguments], cwd=ROOT, check=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-c", "--clean", action="store_true", help="clean this helper's build directory")
    parser.add_argument("-t", "--test", action="store_true", help="run applicable portable/native tests and IDL tests")
    parser.add_argument("-e", "--examples", action="store_true", help="build portable examples")
    parser.add_argument("-p", "--package", action="store_true", help="qualify and package exact committed HEAD")
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--sanitizers", default="", choices=("", "address,undefined", "thread"))
    args = parser.parse_args()
    suffix = "-" + args.sanitizers.replace(",", "-") if args.sanitizers else ""
    directory = (args.build_dir or ROOT / "build" / ("portable" + suffix)).resolve()
    if directory in (ROOT, ROOT.parent, Path("/")):
        parser.error("build directory must be a dedicated output directory")
    if args.clean and directory.exists():
        if any(directory.iterdir()) and not (directory / "CMakeCache.txt").is_file():
            parser.error("refusing to clean a nonempty directory without a CMake build cache")
        shutil.rmtree(directory)
    options = ["-DAETHER_CORE_ONLY=ON", "-DCMAKE_BUILD_TYPE=Release",
               f"-DAETHER_CORE_BUILD_TESTS={'ON' if args.test else 'OFF'}",
               f"-DAETHER_WIRE_BUILD_TESTS={'ON' if args.test else 'OFF'}",
               f"-DAETHER_LITE_CORE_BUILD_TESTS={'ON' if args.test else 'OFF'}",
               f"-DAETHER_CORE_BUILD_EXAMPLES={'ON' if args.examples or args.test else 'OFF'}",
               f"-DAETHER_BUILD_LITE_CORE={'ON' if args.test else 'OFF'}",
               f"-DAETHER_BUILD_BYTE_STREAM={'ON' if args.test else 'OFF'}",
               f"-DAETHER_BUILD_LINUX_IPC={'ON' if args.test and platform.system() == 'Linux' else 'OFF'}",
               f"-DAETHER_BUILD_LINUX_SERVICE={'ON' if args.test and platform.system() == 'Linux' else 'OFF'}",
               f"-DAETHER_BUILD_HOSTED_C={'ON' if args.test and platform.system() == 'Linux' else 'OFF'}"]
    if args.sanitizers:
        flags = f"-fsanitize={args.sanitizers} -fno-omit-frame-pointer"
        options += [f"-DCMAKE_C_FLAGS={flags}", f"-DCMAKE_CXX_FLAGS={flags}",
                    f"-DCMAKE_EXE_LINKER_FLAGS=-fsanitize={args.sanitizers}",
                    f"-DCMAKE_SHARED_LINKER_FLAGS=-fsanitize={args.sanitizers}"]
    run(["cmake", "-S", ROOT, "-B", directory, *options])
    run(["cmake", "--build", directory, "--config", "Release", "--parallel", os.environ.get("AETHER_JOBS", "2")])
    if args.test:
        env = dict(os.environ, PYTEST_DISABLE_PLUGIN_AUTOLOAD="1")
        run(["ctest", "--test-dir", directory, "-C", "Release", "--output-on-failure",
             "--no-tests=error", "--timeout", "60"], env=env)
        run([sys.executable, "-m", "pytest", "tools/ipcgen/test/", "-q"], env=env)
        if platform.system() == "Linux":
            run([sys.executable, "-m", "pytest", "tools/aether_stream/tests/", "-q"], env=env)
    if args.package:
        revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
        destination = tempfile.mkdtemp(prefix="aether-sdk-")
        print(f"Packaging committed {revision}; uncommitted edits are excluded.", flush=True)
        run([sys.executable, ROOT / "tools/release_gate.py", "package", "--sha", revision, "--out", destination])


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        raise SystemExit(error.returncode) from error

#!/usr/bin/env python3
"""Build exact-source ARM SDKs; qualify independent extracted-package consumers.

No downloads, dependency changes, toolchain bundles, hardware access or publishing.
"""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[1]
PROFILES = {
    "m0": ("cortex-m0", "-mthumb", "v6-M"),
    "m0plus": ("cortex-m0plus", "-mthumb", "v6-M"),
    "m4": ("cortex-m4", "-mthumb", "v7E-M"),
    "m7": ("cortex-m7", "-mthumb", "v7E-M"),
    "a9": ("cortex-a9", "-marm", "v7"),
}
FORBIDDEN = re.compile(r"\b(?:_Zn[aw]\w*|_Zd[al]\w*|__cxa_\w*|__gxx_\w*|__aeabi_unwind\w*|(?:malloc|calloc|realloc|free|sbrk)(?:_r)?|pthread_\w*)\b")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(arguments, log, *, timeout=240):
    result = subprocess.run([str(arg) for arg in arguments], capture_output=True,
                            text=True, timeout=timeout)
    with log.open("a") as stream:
        stream.write("$ " + " ".join(map(str, arguments)) + "\n" + result.stdout + result.stderr)
    if result.returncode:
        raise RuntimeError(f"Command failed ({result.returncode}); see {log}: {arguments}")
    return result.stdout + result.stderr


def archive(directory, output):
    # Stable tar metadata; the external archive hash is recorded after creation.
    with output.open("wb") as raw, gzip.GzipFile(filename="", fileobj=raw, mode="wb", mtime=0) as compressed:
        with tarfile.open(fileobj=compressed, mode="w") as tar:
            for path in sorted(directory.rglob("*")):
                info = tar.gettarinfo(str(path), arcname=str(path.relative_to(directory)))
                info.uid = info.gid = 0
                info.uname = info.gname = ""
                info.mtime = 0
                if path.is_file():
                    with path.open("rb") as data:
                        tar.addfile(info, data)
                else:
                    tar.addfile(info)


def toolchain(cpu, mode):
    flags = f"-mcpu={cpu} {mode} -mfloat-abi=soft -ffreestanding -fno-builtin -fno-unwind-tables -fno-asynchronous-unwind-tables"
    return f'''# Aether ARM SDK: {cpu}, software floating ABI. No compiler bundled.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
find_program(CMAKE_AR arm-none-eabi-ar REQUIRED)
find_program(CMAKE_RANLIB arm-none-eabi-ranlib REQUIRED)
# GNU archive defaults can preserve member timestamps. Set deterministic mode
# for creation, append and index generation, for both language drivers.
set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> qcD <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_APPEND "<CMAKE_AR> qD <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_FINISH "<CMAKE_RANLIB> -D <TARGET>")
set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> qcD <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_CXX_ARCHIVE_APPEND "<CMAKE_AR> qD <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_CXX_ARCHIVE_FINISH "<CMAKE_RANLIB> -D <TARGET>")
find_program(CMAKE_C_COMPILER arm-none-eabi-gcc REQUIRED)
if(NOT AETHER_CONSUMER_C_ONLY)
    find_program(CMAKE_CXX_COMPILER arm-none-eabi-g++ REQUIRED)
endif()
set(CMAKE_C_FLAGS_INIT "{flags}")
set(CMAKE_CXX_FLAGS_INIT "{flags} -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit")
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--revision", required=True, help="exact commit/tag resolved before archiving")
    parser.add_argument("--output", type=Path, required=True, help="new or empty evidence directory")
    parser.add_argument("--targets", nargs="+", choices=PROFILES, default=list(PROFILES))
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--skip-m0-execution", action="store_true", help="explicit compile/link-only qualification")
    parser.add_argument("--development-consumer", action="store_true", help="use working-tree consumer fixture; label evidence accordingly")
    args = parser.parse_args()
    if not 1 <= args.jobs <= 64 or len(set(args.targets)) != len(args.targets):
        parser.error("jobs must be1..64 and targets must be unique")
    out = args.output.resolve()
    if out.exists() and any(out.iterdir()):
        parser.error("output must be new or empty")
    out.mkdir(parents=True, exist_ok=True)
    log = out / "commands.log"
    names = ["git", "tar", "cmake", "arm-none-eabi-gcc", "arm-none-eabi-g++",
             "arm-none-eabi-nm", "arm-none-eabi-readelf", "arm-none-eabi-size",
             "arm-none-eabi-ar", "arm-none-eabi-ranlib"]
    if "m0" in args.targets and not args.skip_m0_execution:
        names.append("qemu-system-arm")
    tools = {}
    for name in names:
        path = shutil.which(name)
        if not path:
            parser.error("required tool missing: " + name)
        tools[name] = {"path": path, "version": run([path, "--version"], log).splitlines()[0]}
    revision = run(["git", "-C", ROOT, "rev-parse", args.revision + "^{commit}"], log).strip()
    source_archive = out / "source.tar.gz"
    run(["git", "-C", ROOT, "archive", "--format=tar.gz", "--output", source_archive, revision], log)
    source = out / "source"
    source.mkdir()
    run(["tar", "-xzf", source_archive, "-C", source], log)
    version_match = re.search(r"project\(aether\s+VERSION\s+(\d+\.\d+\.\d+)", (source / "CMakeLists.txt").read_text())
    if not version_match:
        raise RuntimeError("missing committed package version")
    version = "v" + version_match.group(1)
    consumer = (ROOT if args.development_consumer else source) / "tools/package_consumers/arm"
    if not (consumer / "CMakeLists.txt").is_file():
        parser.error("selected revision lacks consumer fixture; commit it or explicitly use --development-consumer")
    consumer_hashes = {str(path.relative_to(consumer)): sha(path) for path in sorted(consumer.rglob("*")) if path.is_file() and "evidence" not in path.parts}
    report = {"version": version, "source_revision": revision, "source_archive_sha256": sha(source_archive),
              "consumer_source": "working-tree development snapshot" if args.development_consumer else "same exact source archive",
              "consumer_sha256": consumer_hashes, "packager_sha256": sha(Path(__file__).resolve()),
              "compiler_target": run(["arm-none-eabi-gcc", "-dumpmachine"], log).strip(),
              "tools": tools, "targets": {}}
    for profile in args.targets:
        cpu, mode, architecture = PROFILES[profile]
        print(f"Building {profile}: {cpu}, soft floating ABI", flush=True)
        target = out / profile
        target.mkdir()
        tc = target / "toolchain.cmake"
        tc.write_text(toolchain(cpu, mode))
        build, sdk, extracted = target / "build", target / "sdk", target / "extracted"
        run(["cmake", "-S", source, "-B", build, f"-DCMAKE_TOOLCHAIN_FILE={tc}",
             "-DCMAKE_BUILD_TYPE=MinSizeRel", "-DAETHER_CORE_ONLY=ON", "-DAETHER_BUILD_LITE_CORE=ON",
             "-DAETHER_CORE_BUILD_TESTS=OFF", "-DAETHER_LITE_CORE_BUILD_TESTS=OFF", "-DAETHER_WIRE_BUILD_TESTS=OFF"], log)
        run(["cmake", "--build", build, "--parallel", args.jobs], log)
        run(["cmake", "--install", build, "--prefix", sdk], log)
        metadata = sdk / "share/aether-arm"
        metadata.mkdir(parents=True)
        shutil.copyfile(tc, metadata / "toolchain.cmake")
        manifest = {"version": version, "profile": profile, "cpu": cpu, "instruction_mode": mode,
                    "float_abi": "soft", "system": "Generic", "language": {"core": "C++20", "wire_lite": "C99"},
                    "source_revision": revision, "source_archive_sha256": sha(source_archive),
                    "toolchain_sha256": sha(tc), "compiler": tools["arm-none-eabi-gcc"],
                    "cxx_compiler": tools["arm-none-eabi-g++"],
                    "qualification": "see external qualification.json; packaging is not hardware/dependency release acceptance"}
        (metadata / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
        libraries = sorted(sdk.rglob("*.a"))
        if {path.name for path in libraries} != {"libaether_core.a", "libaether_wire.a", "libaether_lite_core.a"}:
            raise RuntimeError("unexpected installed library inventory")
        library_symbols = "".join(run(["arm-none-eabi-nm", "-A", "--defined-only", path], log) for path in libraries)
        (target / "library-symbols.txt").write_text(library_symbols)
        if FORBIDDEN.search(library_symbols):
            raise RuntimeError("forbidden allocation/thread/C++ runtime library symbol")
        (sdk / "SHA256SUMS").write_text("".join(f"{sha(path)}  {path.relative_to(sdk)}\n" for path in sorted(sdk.rglob("*")) if path.is_file()))
        package = target / f"aether-arm-{profile}.tar.gz"
        archive(sdk, package)
        extracted.mkdir()
        run(["tar", "-xzf", package, "-C", extracted], log)
        for original in sorted(sdk.rglob("*")):
            if original.is_file() and sha(original) != sha(extracted / original.relative_to(sdk)):
                raise RuntimeError("extracted SDK checksum mismatch")
        data = {"manifest": manifest, "archive": str(package.relative_to(out)), "archive_sha256": sha(package), "consumers": {}}
        for language in ("c", "cpp"):
            cb = target / ("consumer-" + language)
            run(["cmake", "-S", consumer, "-B", cb,
                 f"-DCMAKE_TOOLCHAIN_FILE={extracted / 'share/aether-arm/toolchain.cmake'}",
                 f"-DCMAKE_PREFIX_PATH={extracted}", "-DCMAKE_BUILD_TYPE=MinSizeRel",
                 f"-DAETHER_CONSUMER_C_ONLY={'ON' if language == 'c' else 'OFF'}"], log)
            run(["cmake", "--build", cb, "--parallel", args.jobs], log)
            cache = (cb / "CMakeCache.txt").read_text()
            if language == "c" and "CMAKE_CXX_COMPILER:" in cache:
                raise RuntimeError("C-only consumer configured a C++ compiler")
            for name in ("aether_wire", "aether_lite_core") + (("aether_core",) if language == "cpp" else ()):
                if f"{name}_DIR:PATH={extracted}" not in cache:
                    raise RuntimeError("consumer did not resolve extracted installed package " + name)
            image = cb / "sdk_consumer"
            symbols = run(["arm-none-eabi-nm", image], log)
            undefined = run(["arm-none-eabi-nm", "-u", image], log)
            (cb / "symbols.txt").write_text(symbols)
            (cb / "undefined.txt").write_text(undefined)
            if undefined.strip() or FORBIDDEN.search(symbols) or (language == "c" and re.search(r"\b_Z\w+", symbols)):
                raise RuntimeError("consumer undefined/allocation/thread/C++ runtime symbol audit failed")
            attributes = run(["arm-none-eabi-readelf", "-A", image], log)
            (cb / "attributes.txt").write_text(attributes)
            if not re.search(r"Tag_CPU_arch: " + (r"v6S?-M" if architecture == "v6-M" else re.escape(architecture)) + r"\s", attributes):
                raise RuntimeError("consumer CPU architecture attribute mismatch")
            size = run(["arm-none-eabi-size", image], log)
            (cb / "size.txt").write_text(size)
            result = {"sha256": sha(image), "size": size, "qualification": "cross-compiled and linked only", "execution": None}
            if profile == "m0" and not args.skip_m0_execution:
                execution = run(["qemu-system-arm", "-M", "microbit", "-nographic", "-semihosting-config", "enable=on,target=native", "-kernel", image], log, timeout=20)
                marker = "AETHER INSTALLED ARM " + ("C99" if language == "c" else "CPP") + " SDK PASS"
                if marker not in execution:
                    raise RuntimeError("installed-package Cortex-M0 execution marker missing")
                (cb / "run.log").write_text(execution)
                result.update(qualification="QEMU microbit Cortex-M0 executed", execution=execution)
            data["consumers"][language] = result
        report["targets"][profile] = data
        (out / "qualification.json").write_text(json.dumps(report, indent=2) + "\n")
        print(f"Qualified {profile}: archive {data['archive_sha256']}", flush=True)
    (out / "SHA256SUMS").write_text(f"{sha(source_archive)}  source.tar.gz\n" + "".join(
        f"{value['archive_sha256']}  {value['archive']}\n" for value in report["targets"].values()) +
        f"{sha(out / 'qualification.json')}  qualification.json\n")
    print(f"Evidence: {out}; only M0 executes when enabled, no physical-board claims.")


if __name__ == "__main__":
    main()

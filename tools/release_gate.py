#!/usr/bin/env python3
"""Local packaging and fail-closed GitHub release eligibility checks (no publishing)."""
# SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import tarfile
import tempfile

REPOSITORY = "Mrunmoy/aether"
ROOT = Path(__file__).resolve().parents[1]
SEMVER = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\Z")
LEGACY_TAGS = {"v1.1.0": "935810328a457915a473bc9e6512ca3151a4b5d7",
               "v1.2.0": "0dc5ca88ba3e9de5f2f02108f66679c28bff69a7"}
SHA = re.compile(r"[0-9a-f]{40}\Z")


def version_tuple(value):
    match = SEMVER.fullmatch(value)
    if not match:
        raise ValueError("version must be canonical vMAJOR.MINOR.PATCH")
    return tuple(map(int, match.groups()))


def validate(repository, sha, version, runs, prs, tags, releases):
    """Validate API data; PRs must be full GET /pulls/{number} responses."""
    if repository != REPOSITORY or not SHA.fullmatch(sha):
        raise ValueError("wrong repository or non-exact revision")
    candidate = version_tuple(version)
    if not any(r.get("event") == "push" and r.get("status") == "completed"
               and r.get("conclusion") == "success" and r.get("head_branch") == "main"
               and r.get("head_sha") == sha and r.get("path") == ".github/workflows/ci.yml"
               and r.get("repository", {}).get("full_name") == REPOSITORY
               and r.get("head_repository", {}).get("full_name") == REPOSITORY for r in runs):
        raise ValueError("no successful exact-revision main-push CI")
    if not any(p.get("merged") is True and p.get("state") == "closed"
               and p.get("merged_at") and p.get("merge_commit_sha") == sha
               and p.get("base", {}).get("ref") == "main"
               and p.get("base", {}).get("repo", {}).get("full_name") == REPOSITORY for p in prs):
        raise ValueError("no genuine merged PR to main with exact merge commit")
    existing = set(tags) | {r["tag_name"] for r in releases}
    if version in existing:
        raise ValueError("version already has a tag or release")
    if any(SEMVER.fullmatch(v) and version_tuple(v) >= candidate
           for v in existing if v not in LEGACY_TAGS):
        raise ValueError("version must exceed all existing stable versions")


def command(*args, cwd=ROOT):
    return subprocess.check_output(args, cwd=cwd, text=True).strip()


def api(path, paginate=False):
    args = ["gh", "api", "-H", "Accept: application/vnd.github+json", path]
    if paginate:
        args += ["--paginate", "--slurp"]
    result = json.loads(command(*args))
    return [item for page in result for item in page] if paginate else result


def exact_revision(value):
    if not SHA.fullmatch(value):
        raise ValueError("supply a complete lowercase 40-character commit SHA")
    if command("git", "rev-parse", f"{value}^{{commit}}") != value:
        raise ValueError("revision is not a commit")
    return value


def source_version(sha):
    text = command("git", "show", f"{sha}:CMakeLists.txt")
    match = re.search(r"project\(aether\s+VERSION\s+(\d+\.\d+\.\d+)", text)
    if not match:
        raise ValueError("missing committed project version")
    value = "v" + match.group(1)
    version_tuple(value)
    return value


def check(args):
    sha = exact_revision(args.sha)
    version = args.version or source_version(sha)
    if version != source_version(sha):
        raise ValueError("release version differs from committed project version")
    repo = f"repos/{REPOSITORY}"
    if args.run_id:
        runs = [api(f"{repo}/actions/runs/{args.run_id}")]
    else:
        pages = json.loads(command("gh", "api", "--paginate", "--slurp",
                                  f"{repo}/actions/workflows/ci.yml/runs?event=push&branch=main&head_sha={sha}&per_page=100"))
        runs = [r for page in pages for r in page["workflow_runs"]]
    prs = [api(f"{repo}/pulls/{p['number']}") for p in api(f"{repo}/commits/{sha}/pulls?per_page=100", True)]
    tag_records = api(f"{repo}/tags?per_page=100", True)
    for name, expected in LEGACY_TAGS.items():
        if not any(t["name"] == name and t["commit"]["sha"] == expected for t in tag_records):
            raise ValueError("preserved legacy tag changed or missing: " + name)
    tags = [t["name"] for t in tag_records]
    releases = api(f"{repo}/releases?per_page=100", True)
    validate(os.environ.get("GITHUB_REPOSITORY", REPOSITORY), sha, version, runs, prs, tags, releases)
    comparison = api(f"{repo}/compare/{sha}...main")
    if comparison.get("status") not in ("ahead", "identical"):
        raise ValueError("selected revision is not an ancestor of current main")
    print(json.dumps({"sha": sha, "version": version, "repository": REPOSITORY}))
    if args.output:
        with open(args.output, "a", encoding="utf-8") as stream:
            stream.write(f"sha={sha}\nversion={version}\n")


def package(args):
    # Packaging remains local. Release eligibility and dispatch gates above/below
    # are deliberately unchanged; no successful local build authorizes release.
    import gzip
    import shutil
    import sys

    sha = exact_revision(args.sha)
    version = source_version(sha)
    epoch = int(command("git", "show", "-s", "--format=%ct", sha))
    defaults = "core,lite,shared,linux,byte,idl,python" if platform.system() == "Linux" else "core,lite,idl"
    selected = set(os.environ.get("AETHER_PACKAGE_SDKS", defaults).split(","))
    if not selected or not selected <= {"core", "lite", "shared", "linux", "byte", "hosted-dev", "idl", "python"}:
        raise ValueError("AETHER_PACKAGE_SDKS must select core,lite,shared,linux,byte,hosted-dev,idl,python (comma-separated)")
    if selected.intersection({"shared", "linux", "hosted-dev"}) and platform.system() != "Linux":
        raise ValueError("Shared-memory/native Linux/hosted-dev SDK packaging requires native Linux execution")
    if "python" in selected and platform.system() != "Linux":
        raise ValueError("Python SDK qualification currently requires native Linux socketpair/PTY execution")
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if any(out.iterdir()):
        raise ValueError("package output directory must be empty")
    source = out / f"aether-source-{version}-{sha[:12]}.tar.gz"
    subprocess.run(["git", "archive", "--format=tar.gz", f"--output={source}", sha], cwd=ROOT, check=True)
    source_hash = hashlib.sha256(source.read_bytes()).hexdigest()
    env = dict(os.environ, SOURCE_DATE_EPOCH=str(epoch), PYTHONDONTWRITEBYTECODE="1",
               PYTEST_DISABLE_PLUGIN_AUTOLOAD="1")
    # IDL's actual compiled consumers require test-only core/lite installations,
    # even when only the architecture-independent tooling archive is requested.
    needed = selected | ({"core", "lite"} if "idl" in selected else set())
    if "python" in selected:
        needed.update({"core", "lite", "idl"})  # Test dependencies, not Python archive contents.
    if "byte" in selected:
        needed.add("core")
        if platform.system() == "Linux":
            needed.add("lite")  # PTY qualification only, not embedded in byte SDK.
    if "hosted-dev" in selected:
        needed.update({"core", "shared"})
    packages = []

    def run(arguments, cwd):
        subprocess.run([str(item) for item in arguments], cwd=cwd, env=env, check=True)

    def deterministic_archive(path, directory):
        with path.open("wb") as stream:
            with gzip.GzipFile(filename="", mode="wb", fileobj=stream, mtime=0) as compressed:
                with tarfile.open(fileobj=compressed, mode="w", format=tarfile.PAX_FORMAT) as archive:
                    for item in sorted(directory.rglob("*")):
                        info = archive.gettarinfo(str(item), arcname=item.relative_to(directory).as_posix())
                        info.uid = info.gid = 0
                        info.uname = info.gname = ""
                        info.mtime = epoch
                        info.pax_headers = {}
                        info.mode = 0o755 if item.is_dir() or info.mode & 0o111 else 0o644
                        if info.isfile():
                            with item.open("rb") as content:
                                archive.addfile(info, content)
                        else:
                            archive.addfile(info)

    with tempfile.TemporaryDirectory(prefix="aether-package-") as temporary:
        work = Path(temporary)
        snapshot = work / "source"
        snapshot.mkdir()
        with tarfile.open(source) as archive:
            archive.extractall(snapshot, filter="data")
        if "idl" in selected and not (snapshot / "tools/ipcgen/CMakeLists.txt").is_file():
            raise ValueError("selected commit predates the installable IDL SDK; select older supported SDKs explicitly")
        prefixes = {}
        configurations = {
            "core": (snapshot / "core", []),
            "lite": (snapshot / "aether-lite/portable", []),
            "shared": (snapshot / "transports/shared_memory", []),
            "linux": (snapshot, ["-DAETHER_CORE_ONLY=ON", "-DAETHER_BUILD_LINUX_IPC=ON",
                                 "-DAETHER_BUILD_LINUX_SERVICE=ON", "-DAETHER_BUILD_HOSTED_C=ON"]),
            "byte": (snapshot / "transports/byte_stream", []),
            "hosted-dev": (snapshot / "transports/hosted_ipc", ["-DAETHER_HOSTED_IPC_POSIX_TEST=ON"]),
            "idl": (snapshot / "tools/ipcgen", []),
            "python": (snapshot / "tools/aether_stream", []),
        }
        labels = {"core": "core-wire", "lite": "lite-c99", "shared": "shared-memory", "linux": "linux-ipc", "byte": "byte-stream", "hosted-dev": "hosted-development", "idl": "idl", "python": "python-stream"}
        for component in (item for item in ("core", "lite", "shared", "linux", "byte", "hosted-dev", "idl", "python") if item in needed):
            source_dir, options = configurations[component]
            build = work / ("build-" + component)
            install = work / ("install-" + component)
            if component in ("byte", "hosted-dev"):
                dependencies = ["core"]
                if component == "byte" and platform.system() == "Linux":
                    dependencies.append("lite")
                if component == "hosted-dev":
                    dependencies.append("shared")
                options = [*options, "-DCMAKE_PREFIX_PATH=" + ";".join(str(prefixes[item]) for item in dependencies),
                           "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF", "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF"]
            run(["cmake", "-S", source_dir, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                 "-DCMAKE_INSTALL_LIBDIR=lib", *options], snapshot)
            run(["cmake", "--build", build, "--config", "Release", "--parallel", "2"], snapshot)
            if component == "idl":
                run([sys.executable, "-m", "pytest", "tools/ipcgen/test/", "-q"], snapshot)
            elif component != "python":
                run(["ctest", "--test-dir", build, "-C", "Release", "--output-on-failure",
                     "--no-tests=error", "--timeout", "60"], snapshot)
            if component in ("byte", "hosted-dev"):
                shutil.copytree(prefixes["core"], install, dirs_exist_ok=True)
                if component == "hosted-dev":
                    shutil.copytree(prefixes["shared"], install, dirs_exist_ok=True)
            run(["cmake", "--install", build, "--config", "Release", "--prefix", install], snapshot)
            compilers = {}
            for language in ("C", "CXX"):
                descriptions = sorted((build / "CMakeFiles").glob(f"*/CMake{language}Compiler.cmake"))
                if descriptions:
                    description = descriptions[0].read_text()
                    fields = {}
                    for field in ("ID", "VERSION", "FRONTEND_VARIANT"):
                        match = re.search(rf'set\(CMAKE_{language}_COMPILER_{field} "([^\"]*)"\)', description)
                        if match:
                            fields[field.lower()] = match.group(1)
                    compilers[language] = fields
            manifest = {"repository": REPOSITORY, "commit": sha, "version": version,
                        "sdk": labels[component], "source_archive_sha256": source_hash,
                        "source_epoch": epoch, "configuration": "Release", "compilers": compilers,
                        "platform": "any-python3" if component in ("idl", "python") else platform.system().lower(),
                        "architecture": "any" if component in ("idl", "python") else platform.machine(),
                        "scope": "local committed-source package qualification; not release authorization"}
            if component == "python":
                manifest["qualification"] = {
                    "native_test_os": "Linux", "socketpair_pty_tests": True,
                    "architecture_independent_source": True,
                    "macos_native_qualified": False, "windows_native_qualified": False,
                    "physical_uart_qualified": False, "runtime_dependencies": ["Python >= 3.9"],
                    "idl_core_lite_are_test_only": True}
            if component == "linux":
                manifest["qualification"] = {
                    "native_test_os": "Linux",
                    "installed_components": ["core", "wire", "shared_memory", "linux_ipc", "linux_service", "hosted_c"],
                    "service_and_c99_process_consumers": True}
            if component == "byte":
                manifest["qualification"] = {
                    "native_test_os": platform.system(), "bounded_pump_tests": True,
                    "posix_pty_tests": platform.system() == "Linux",
                    "physical_uart_usb_qualified": False,
                    "embedded_dependencies": ["core", "wire"], "lite_is_test_only": True}
            if component == "hosted-dev":
                manifest["qualification"] = {
                    "development_only": True, "backend": "POSIX", "native_test_os": "Linux",
                    "macos_native_qualified": False, "windows_native_qualified": False,
                    "embedded_dependencies": ["core", "wire", "shared_memory"],
                    "scope": "Linux POSIX development tests; not Darwin/Windows native qualification"}
            (install / "AETHER_SDK.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
            suffix = "any" if component in ("idl", "python") else f"{platform.system().lower()}-{platform.machine()}"
            filename = f"aether-{labels[component]}-sdk-{version}-{sha[:12]}-{suffix}.tar.gz"
            archive_path = (out if component in selected else work) / filename
            deterministic_archive(archive_path, install)
            extracted = work / "extracted" / component
            extracted.mkdir(parents=True)
            with tarfile.open(archive_path) as archive:
                archive.extractall(extracted, filter="data")
            prefixes[component] = extracted
            if component in selected:
                packages.append({"sdk": component, "archive": filename, "manifest": manifest})

        def consume(name, original, components, executable=None, options=(), ctest=False):
            consumer = work / "consumers" / name
            shutil.copytree(original, consumer)
            build = work / "consumers" / (name + "-build")
            prefix = ";".join(str(prefixes[item]) for item in components)
            run(["cmake", "-S", consumer, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                 f"-DCMAKE_PREFIX_PATH={prefix}", "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF",
                 "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF", *options], consumer)
            for line in (build / "CMakeCache.txt").read_text().splitlines():
                if re.match(r"aether_\w+_DIR:PATH=", line):
                    resolved = Path(line.split("=", 1)[1]).resolve()
                    if not any(resolved.is_relative_to(root) for root in prefixes.values()):
                        raise ValueError("consumer resolved Aether outside extracted archives: " + line)
            run(["cmake", "--build", build, "--config", "Release", "--parallel", "2"], consumer)
            if ctest:
                run(["ctest", "--test-dir", build, "-C", "Release", "--output-on-failure",
                     "--no-tests=error", "--timeout", "60"], consumer)
            if executable:
                candidates = [build / "Release" / (executable + ".exe"), build / "Release" / executable,
                              build / (executable + ".exe"), build / executable]
                binary = next((path for path in candidates if path.is_file()), None)
                if binary is None:
                    raise ValueError("installed consumer binary missing: " + executable)
                run([binary], consumer)

        if "core" in needed:
            consume("core", snapshot / "core/examples/consume", ["core"], "consumer")
        if "lite" in needed:
            consume("lite", snapshot / "aether-lite/portable/tests/consumer", ["lite"], "aether_lite_consumer")
        if "shared" in selected:
            consume("standalone-shared", snapshot / "transports/shared_memory/tests/consumer",
                    ["shared"], "consumer")
        if "linux" in selected:
            consume("shared", snapshot / "transports/shared_memory/tests/consumer", ["linux"],
                    "consumer", options=["-DWITH_SENDER=ON"])
            # Preserve the existing consumer's relative reference to its process test.
            linux_source = work / "linux-consumer-source"
            shutil.copytree(snapshot / "transports/linux_ipc/tests", linux_source)
            (linux_source / "consumer" / "linux_ipc_test.cpp").write_bytes((linux_source / "linux_ipc_test.cpp").read_bytes())
            project = linux_source / "consumer" / "CMakeLists.txt"
            project.write_text(project.read_text().replace("../linux_ipc_test.cpp", "linux_ipc_test.cpp"))
            consume("linux", linux_source / "consumer", ["linux"], ctest=True)
            for module, fixture in (("linux_service", "service_test.cpp"), ("hosted_c", "process_test.c")):
                test_source = snapshot / "transports" / module / "tests"
                copied = work / (module + "-consumer-source")
                shutil.copytree(test_source / "consumer", copied)
                shutil.copy2(test_source / fixture, copied / fixture)
                project = copied / "CMakeLists.txt"
                project.write_text(project.read_text().replace("../" + fixture, fixture))
                consume(module, copied, ["linux"], ctest=True)
        for component, module, fixture in (("byte", "byte_stream", "pump_test.cpp"),
                                            ("hosted-dev", "hosted_ipc", "hosted_ipc_test.cpp")):
            if component not in selected:
                continue
            test_source = snapshot / "transports" / module / "tests"
            copied = work / (component + "-consumer-source")
            shutil.copytree(test_source / "consumer", copied)
            shutil.copy2(test_source / fixture, copied / fixture)
            project = copied / "CMakeLists.txt"
            project.write_text(project.read_text().replace("../" + fixture, fixture))
            consume(component, copied, [component], ctest=True)
        if "idl" in needed:
            contracts = work / "contract-source"
            shutil.copytree(snapshot / "tools/package_consumers/contracts", contracts)
            for name in ("events.idl", "sensor.idl", "cross_service.c", "cross_service.h", "cross_main.c", "cross_cpp.cpp"):
                shutil.copy2(snapshot / "tools/ipcgen/test/fixtures/core" / name, contracts / name)
            consume("contracts", contracts, ["idl", "core", "lite"], ctest=True)
        if "python" in selected:
            # Tests import and launch the extracted module, using generated C99
            # peers from extracted IDL/lite. No native libraries enter the archive.
            env.update(AETHER_STREAM_PACKAGE_PREFIX=str(prefixes["python"]),
                       AETHER_STREAM_IPCGEN=str(prefixes["idl"] / "bin/aether-ipcgen.py"),
                       AETHER_STREAM_SDK_PREFIX=str(prefixes["lite"]))
            run([sys.executable, "-m", "pytest", "tools/aether_stream/tests", "-q"], snapshot)
    provenance = {"repository": REPOSITORY, "commit": sha, "version": version,
                  "scope": "local SDK build/tests and extracted consumers; not final release acceptance",
                  "source_archive": "git archive; submodule contents are not embedded",
                  "source_archive_sha256": source_hash, "sdks": packages,
                  "platform": platform.platform(), "cmake": command("cmake", "--version").splitlines()[0]}
    (out / "provenance.json").write_text(json.dumps(provenance, indent=2, sort_keys=True) + "\n")
    files = sorted(out.iterdir())
    (out / "SHA256SUMS").write_text("".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in files))
    print(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="operation", required=True)
    gate = sub.add_parser("check", help="read-only API eligibility check")
    gate.add_argument("--sha", required=True)
    gate.add_argument("--version")
    gate.add_argument("--run-id", type=int)
    gate.add_argument("--output")
    pack = sub.add_parser("package", help="build/test/install an exact committed snapshot")
    pack.add_argument("--sha", required=True)
    pack.add_argument("--out", required=True)
    sub.add_parser("next-version", help="suggest next stable version from committed HEAD and local tags")
    sub.add_parser("list", help="list GitHub releases (read only)")
    trigger = sub.add_parser("trigger", help="explicitly dispatch the guarded release workflow")
    trigger.add_argument("--sha", required=True)
    trigger.add_argument("--authorize-dispatch", action="store_true")
    args = parser.parse_args()
    if args.operation == "check":
        check(args)
    elif args.operation == "package":
        package(args)
    elif args.operation == "next-version":
        sha = command("git", "rev-parse", "HEAD")
        version = source_version(sha)
        tags = command("git", "tag", "--list").splitlines()
        newest = max((version_tuple(v) for v in tags if SEMVER.fullmatch(v) and v not in LEGACY_TAGS), default=(0, 0, 0))
        if version_tuple(version) <= newest:
            version = f"v{newest[0]}.{newest[1]}.{newest[2] + 1}"
        print(version)
    elif args.operation == "list":
        print(command("gh", "release", "list", "--repo", REPOSITORY, "--limit", "100"))
    elif args.operation == "trigger":
        if not args.authorize_dispatch:
            raise ValueError("trigger requires --authorize-dispatch")
        sha = exact_revision(args.sha)
        print(command("gh", "workflow", "run", "release.yml", "--repo", REPOSITORY,
                      "--ref", "main", "-f", f"sha={sha}", "-f", "authorize=true"))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from error

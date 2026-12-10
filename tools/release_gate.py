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
    if any(SEMVER.fullmatch(v) and version_tuple(v) >= candidate for v in existing):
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
    tags = [t["name"] for t in api(f"{repo}/tags?per_page=100", True)]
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
    sha = exact_revision(args.sha)
    version = source_version(sha)
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if any(out.iterdir()):
        raise ValueError("package output directory must be empty")
    source = out / f"aether-source-{version}-{sha[:12]}.tar.gz"
    subprocess.run(["git", "archive", "--format=tar.gz", f"--output={source}", sha], cwd=ROOT, check=True)
    with tempfile.TemporaryDirectory(prefix="aether-package-") as temporary:
        snapshot = Path(temporary) / "source"
        snapshot.mkdir()
        # Trusted local commit archive; reject links escaping extraction root.
        with tarfile.open(source) as archive:
            archive.extractall(snapshot, filter="data")
        subprocess.run(["bash", "tools/build.sh", "release"], cwd=snapshot, check=True)
        subprocess.run(["bash", "tools/build.sh", "consume"], cwd=snapshot, check=True)
        install = Path(temporary) / "install"
        subprocess.run(["cmake", "--install", "build/core-release", "--config", "Release", "--prefix", str(install)], cwd=snapshot, check=True)
        sdk = out / f"aether-core-sdk-{version}-{platform.system().lower()}-{platform.machine()}.tar.gz"
        with tarfile.open(sdk, "w:gz") as archive:
            archive.add(install, arcname=".")
    provenance = {"repository": REPOSITORY, "commit": sha, "version": version,
                  "scope": "independent core SDK; not final integrated acceptance",
                  "source_archive": "git archive; submodule contents are not embedded",
                  "platform": platform.platform(), "cmake": command("cmake", "--version").splitlines()[0],
                  "compiler": command(os.environ.get("CXX", "c++"), "--version").splitlines()[0]}
    (out / "provenance.json").write_text(json.dumps(provenance, indent=2) + "\n")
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
        newest = max((version_tuple(v) for v in tags if SEMVER.fullmatch(v)), default=(0, 0, 0))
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

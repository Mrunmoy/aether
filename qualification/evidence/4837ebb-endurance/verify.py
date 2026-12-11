#!/usr/bin/env python3
"""Verify retained eight-hour campaign accounting, hashes and committed inputs."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

REVISION = "4837ebb22b55e2f71282a32a65f57d23179eef22"


def check(condition, description):
    if not condition:
        raise ValueError(description)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fields(text):
    return dict(line.split("=", 1) for line in text.splitlines() if "=" in line)


def numbers(line):
    return {key: int(value) for key, value in re.findall(r"(\w+)=(\d+)", line)}


def verify(root, repository):
    reports = {}
    memory = {}
    for mode in ("shared", "rpc", "lifecycle", "stream"):
        directory = root / ("retry-stream" if mode == "stream" else mode)
        report = json.loads((directory / "terminal.json").read_text())
        manifest = fields((directory / "manifest.txt").read_text())
        check(manifest["base_revision"] == REVISION, mode + " revision")
        check(manifest["commit_pinned"] == "true" and manifest["runner_exit_code"] == "0", mode + " runner")
        check(report["passed"] and report["duration_met"], mode + " result")
        check(report["requested_seconds"] == 28800 and report["elapsed_seconds"] >= 28800, mode + " duration")
        check(report["operation_limit"] == 0 and report["seed"] == 20261210, mode + " configuration")
        check(report["integrity_failures"] == 0 and report["operations"] > 0, mode + " integrity")
        binary = directory / "build" / ("aether_stream_campaign" if mode == "stream" else "aether_process_campaign")
        check(digest(binary) == manifest["binary_sha256"], mode + " binary hash")
        check(digest(directory / "source.tar") == manifest["source_sha256"], mode + " source hash")
        paths = (["protocol", "qualification/stream"] if mode == "stream" else
                 ["LICENSE", "protocol", "core", "transports/shared_memory", "transports/linux_ipc", "qualification/processes"])
        archived = subprocess.check_output(["git", "-C", str(repository), "archive", "--format=tar", REVISION, *paths])
        check(hashlib.sha256(archived).hexdigest() == manifest["source_sha256"], mode + " exact committed archive")
        tests = 2 if mode == "stream" else 3
        check(f"100% tests passed, 0 tests failed out of {tests}" in (directory / "preflight.log").read_text(), mode + " preflight")
        n = report["operations"]
        if mode == "stream":
            check(report["stopped_by"] == "duration", "stream stopping condition")
            check(report["persistent_contexts"] == 2 and report["context_reconstructions"] == 0, "stream contexts")
            check(report["frames_prepared"] == report["frames_accepted"] + report["frames_abandoned_before_acceptance"], "stream frames")
            check(report["malformed_frames"] == report["parser_rejections"], "stream rejections")
            check(report["interruption_resets"] == report["frames_abandoned_before_acceptance"], "stream interruptions")
            check(report["bytes_offered"] == report["bytes_consumed"] + report["backpressure_checks"], "stream bytes")
            check(all(report[key] > 0 for key in ("frames_accepted", "malformed_frames", "interruption_resets", "backpressure_checks", "bytes_consumed")), "stream exercised cases")
        else:
            check(report["whole_runtime_reconstructions"] == 0, mode + " reconstruction")
            check(report["fd_initial"] == report["fd_final"], mode + " descriptors")
            check(report["sent"] == report["received"], mode + " delivery")
            check(len({report[f"glibc_allocated_{position}_bytes"] for position in ("initial", "final", "min", "max")}) == 1, mode + " allocator occupancy")
            if mode in ("shared", "rpc"):
                check(report["sent"] == 16 * n, mode + " batches")
                check(report["peers_reaped"] == report["peers_normal_exit"] == 1 and report["peers_killed"] == 0, mode + " child cleanup")
            if mode == "rpc":
                check(report["responded"] == 12 * n and report["cancelled"] == report["expired"] == 2 * n, "RPC terminal outcomes")
                check(report["late_responses"] == 4 * n and report["full_rejections"] == n, "RPC bounded rejection")
                check(report["responded"] + report["cancelled"] + report["expired"] == report["sent"], "RPC balance")
            if mode == "lifecycle":
                check(report["sent"] == report["peers_reaped"] == report["connections_reclaimed"] == n, "lifecycle cleanup")
                check(report["peers_killed"] == n // 2 and report["peers_normal_exit"] + report["peers_killed"] == n, "lifecycle exits")
                check(report["stale_senders_rejected"] == n - 1, "lifecycle generations")
                check(report["resources_registered"] == report["resources_reclaimed"] == n, "lifecycle resources")
                check(report["leases_created"] == 3 * n, "lifecycle lease creation")
                check(report["queued_leases_released"] == report["held_leases_retired"] == report["live_leases_released"] == n, "lifecycle lease balance")
                check(report["retirement_denied"] == 2 * n and report["reclaim_retries"] == n, "lifecycle recovery checks")
        prefix = "rss" if mode == "stream" else "parent_rss"
        rss = {position: report[f"{prefix}_{position}_kib"] for position in ("initial", "final", "min", "max")}
        check(0 < rss["min"] <= min(rss["initial"], rss["final"]) <= max(rss["initial"], rss["final"]) <= rss["max"], mode + " RSS bounds")
        memory[mode] = rss | {"final_minus_initial_kib": rss["final"] - rss["initial"], "observed_span_kib": rss["max"] - rss["min"]}
        if mode == "stream":
            checkpoints = [numbers(line) for line in (directory / "campaign.log").read_text().splitlines() if line.startswith("checkpoint ")]
            check(len(checkpoints) > 1, "stream checkpoint evidence")
            check(all(a["operations"] < b["operations"] for a, b in zip(checkpoints, checkpoints[1:])), "stream checkpoint progress")
            check(checkpoints[-1]["operations"] <= n, "stream terminal progress")
            check(all(rss["min"] <= row["rss_kib"] <= rss["max"] for row in checkpoints), "stream checkpoint RSS")
            memory[mode]["checkpoint_count"] = len(checkpoints)
            memory[mode]["checkpoint_rss_values_kib"] = sorted({row["rss_kib"] for row in checkpoints})
        reports[mode] = report

    directory = root / "retry-daq"
    configuration = fields((directory / "configuration.txt").read_text())
    check(configuration["revision"] == REVISION and configuration["duration_seconds"] == "28800" and configuration["exit_status"] == "0", "DAQ configuration/exit")
    expected_files = {"source.tar.gz", "sdk.tar.gz", "campaign-build/aether_daq_campaign"}
    expected_files.update(f"campaign-build/generated/{role}{suffix}" for role in ("diagnostics", "networking", "sensor_configuration", "storage") for suffix in ("_core.hpp", "_schema.json"))
    observed_files = []
    for line in (directory / "SHA256SUMS").read_text().splitlines():
        expected, original = line.split(maxsplit=1)
        relative = original.split("/retry-daq/", 1)[1]
        observed_files.append(relative)
        check(digest(directory / relative) == expected, "DAQ hash " + relative)
    check(len(observed_files) == len(expected_files) and set(observed_files) == expected_files, "DAQ complete hash inventory")
    archived = subprocess.check_output(["git", "-C", str(repository), "archive", "--format=tar.gz", REVISION])
    check(hashlib.sha256(archived).hexdigest() == digest(directory / "source.tar.gz"), "DAQ exact committed source")
    lines = (directory / "run.log").read_text().splitlines()
    terminal = [numbers(line) for line in lines if line.startswith("PASS seconds=")]
    elapsed = [numbers(line) for line in lines if line.startswith("elapsed_ns=")]
    check(len(terminal) == len(elapsed) == 1, "DAQ unique terminal records")
    result = terminal[0] | elapsed[0]
    check(result["seconds"] == 28800 and result["elapsed_ns"] >= 28800 * 10**9, "DAQ duration")
    check(result["produced"] == result["reclaimed"] == 28800 * 40, "DAQ scheduled volume/reclamation")
    check(result["configured_acquisition_bytes_per_second"] == 163840, "DAQ configured acquisition rate")
    check(result["integrity_failures"] == result["remaining_resources"] == result["remaining_leases"] == 0, "DAQ terminal ownership")
    check(result["parent_threads"] == 1 and result["peak_resources"] <= 128 and result["peak_leases"] <= 512, "DAQ bounded resources")
    consumers = []
    for index in range(4):
        rows = [numbers(line) for line in lines if line.startswith(f"consumer={index} ")]
        check(len(rows) == 3, "DAQ consumer report count")
        consumer = {}
        for row in rows:
            consumer.update(row)
        check(consumer["threads"] == 1 and consumer["typed_service"] == 1001 + index, "DAQ consumer identity/thread")
        check(consumer["accepted"] + consumer["rejected"] == result["produced"], "DAQ delivery balance")
        check(consumer["rpc"] == consumer["typed_decoded"] == consumer["responded"] + consumer["cancelled"] + consumer["timeout"], "DAQ RPC balance")
        check(consumer["typed_verified"] == consumer["responded"] and consumer["nonresponse_preserved"] == consumer["cancelled"] + consumer["timeout"], "DAQ typed completion")
        check(consumer["late"] == consumer["cancelled"] + consumer["timeout"], "DAQ late responses")
        check(all(consumer[key] > 0 for key in ("accepted", "rpc", "responded", "cancelled", "timeout", "wake_batches")), "DAQ exercised operations")
        if index == 1:
            check(consumer["stalls"] > 0 and consumer["rejected"] > 0, "DAQ storage backpressure")
        consumers.append(consumer)
    reports["daq"] = result | {"consumers": consumers}
    heartbeats = [numbers(line) for line in lines if line.startswith("HEARTBEAT ")]
    check(len(heartbeats) > 1, "DAQ heartbeat evidence")
    check(all(a["elapsed_ns"] < b["elapsed_ns"] and a["produced"] < b["produced"] for a, b in zip(heartbeats, heartbeats[1:])), "DAQ heartbeat progress")
    check(heartbeats[-1]["elapsed_ns"] < result["elapsed_ns"] and heartbeats[-1]["produced"] <= result["produced"], "DAQ terminal progress")
    check(all(0 < row["maxrss_kib"] <= result["parent_maxrss_kib"] and row["live_resources"] <= 128 and row["live_leases"] <= 512 for row in heartbeats), "DAQ heartbeat resource bounds")
    check(all(consumer["maxrss_kib"] > 0 for consumer in consumers), "DAQ consumer memory telemetry")
    memory["daq"] = {"heartbeat_count": len(heartbeats), "heartbeat_peak_rss_values_kib": sorted({row["maxrss_kib"] for row in heartbeats}), "terminal_parent_peak_rss_kib": result["parent_maxrss_kib"], "consumer_peak_rss_kib": [consumer["maxrss_kib"] for consumer in consumers]}
    return {"revision": REVISION, "required_seconds_each": 28800, "verified_campaigns": reports,
            "memory_observations": memory,
            "memory_scope": "Observed RSS ranges/checkpoints and allocator occupancy; not proof of zero allocation or absence of every leak. Process reports retain aggregate ranges, not a per-sample time series. DAQ reports peak RSS, not current RSS.",
            "scope": "Independent Linux endurance; no Aeolus/Ouroboros integrated acceptance."}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("evidence_root", type=Path)
    parser.add_argument("--repository", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(verify(args.evidence_root, args.repository), indent=2))

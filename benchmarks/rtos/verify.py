#!/usr/bin/env python3
"""Recompute reported nearest-rank quantiles from every preserved sample."""
import csv
import json
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
summary = json.loads((root / "summary.json").read_text())
assert summary["passed"] is True
rows = list(csv.DictReader((root / "samples.csv").open()))
assert set(row["mode"] for row in rows) == set(summary["distributions"])
timed = [row for row in rows if row["mode"] != "clock_pair"]
start = summary["warmup_per_mode"] * 4 + 1
assert sorted(int(row["execution_sequence"]) for row in timed) == list(range(start, start + len(timed)))
for row in timed:
    assert (int(row["execution_sequence"]) - 1) // 4 - summary["warmup_per_mode"] == int(row["sample"])
for mode, stats in summary["distributions"].items():
    entries = [row for row in rows if row["mode"] == mode]
    assert [int(row["sample"]) for row in entries] == list(range(stats["samples"]))
    values = sorted(int(row["round_trip_ns"]) for row in entries)
    assert all(value >= 0 for value in values)
    for percentile in (50, 95, 99):
        index = (len(values) * percentile + 99) // 100 - 1
        assert values[index] == stats[f"p{percentile}_ns"]
    assert values[-1] == stats["max_ns"]
print(f"Verified {len(rows)} raw samples and all reported distributions")

if "one_way_readiness" in summary:
    for mode, directions in summary["one_way_readiness"].items():
        entries = [row for row in rows if row["mode"] == mode]
        for row in entries:
            a, b, c, d = (int(row[key]) for key in ("forward_send_ns", "forward_wait_return_ns", "reply_send_ns", "reply_wait_return_ns"))
            assert a <= b <= c <= d
            assert int(row["forward_ns"]) == b-a and int(row["reply_ns"]) == d-c
        for direction in ("forward", "reply"):
            values = sorted(int(row[direction+"_ns"]) for row in entries)
            stats = directions[direction]["wait_return"]
            assert stats["samples"] == len(values)
            for percentile in (50,95,99):
                assert values[(len(values)*percentile+99)//100-1] == stats[f"p{percentile}_ns"]
            assert values[-1] == stats["max_ns"]
    print("Verified matched forward/reply wait-return timestamps and distributions")

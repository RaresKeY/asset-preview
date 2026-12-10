#!/usr/bin/env python3
"""Run with tools/offscreen.sh env ASSET_PREVIEW_GPU_TEST=1 python3 tools/profile_inspection.py."""
import argparse
import hashlib
import json
import math
import os
import statistics
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from inspection_fixture import fixture_document
from inspection_integration import InspectionIntegration
from integration import ticks


def grid_model():
    document, binary = fixture_document()
    count = 256
    document["nodes"] = [{"name": f"Part{i}", "mesh": 0, "translation": [3 * (i % 16), 3 * (i // 16), 0]}
                         for i in range(count)]
    document["scenes"] = [{"nodes": list(range(count))}]
    encoded = json.dumps(document).encode()
    encoded += b" " * (-len(encoded) % 4)
    binary += b"\0" * (-len(binary) % 4)
    chunks = struct.pack("<I4s", len(encoded), b"JSON") + encoded + struct.pack("<I4s", len(binary), b"BIN\0") + binary
    return struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks


def run(model_path):
    fixture = InspectionIntegration()
    try:
        fixture.setUp()
        if model_path:
            fixture.model = model_path.resolve(strict=True)
        else:
            fixture.model.write_bytes(grid_model())
        with fixture.model.open("rb") as source:
            fixture.sha = hashlib.file_digest(source, "sha256").hexdigest()
        state = fixture.open_inspection()
        fixture.inspect("display", display={"part_colors": True})
        report = {"renderer": fixture.hardware_renderer(), "parts": state["part_count"], "model_sha256": fixture.sha}

        def measure(name, action):
            start = time.perf_counter_ns()
            action(0)
            first_ms = (time.perf_counter_ns() - start) / 1e6
            fixture.settle()
            before = fixture.row()["metrics"]
            cpu = ticks(fixture.process.pid)
            samples = []
            for index in range(1, 33):
                start = time.perf_counter_ns()
                action(index)
                samples.append((time.perf_counter_ns() - start) / 1e6)
            after = fixture.row()["metrics"]
            cpu_ms = 1000 * (ticks(fixture.process.pid) - cpu) / os.sysconf("SC_CLK_TCK")
            report[name] = {"first_rpc_ms": round(first_ms, 2), "server_cpu_ms_per_request": round(cpu_ms / len(samples), 2),
                            "samples": len(samples), "rpc_median_ms": round(statistics.median(samples), 2),
                            "rpc_p95_ms": round(sorted(samples)[math.ceil(.95 * len(samples)) - 1], 2),
                            "cap_builds": after["cap_builds"] - before["cap_builds"]}

        if state["capabilities"]["explosion"]:
            measure("explode", lambda i: fixture.inspect("display", display={"explosion": (i % 8) / 16}))
        fixture.inspect("display", display={"explosion": 0})
        low, high = state["bounds"][:2]

        def move_plane(index):
            column = index % 16
            x = low + (column + .5) / 16 * (high - low) if model_path else 3 * column + .1
            fixture.inspect("cut", axis="x", position=x)

        measure("cut", move_plane)
        print(json.dumps(report, indent=2))
    finally:
        fixture.doCleanups()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", type=Path, help="Profile a local static glTF/GLB using its X bounds")
    run(parser.parse_args().model)

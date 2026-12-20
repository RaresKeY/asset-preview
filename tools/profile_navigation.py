#!/usr/bin/env python3
"""Time visible Overview navigation and verify watcher ownership in an isolated Linux session."""
import argparse
import json
import os
from pathlib import Path
import statistics
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from files_integration import FilesIntegration


def measure(binary, count, shared, samples):
    os.environ["ASSET_PREVIEW_BINARY"] = str(binary.resolve())
    scene = FilesIntegration()
    try:
        scene.setUp()
        scene.stop()
        source = scene.root / "source"
        source.mkdir()
        projects = [dict(id=f"p{i}", label=f"Project {i}", current=f"f{i}") for i in range(count // 9)]
        entries = []
        for i in range(count):
            path = source / f"Reference {0 if shared else i}.txt"
            if not shared or not i:
                path.write_text("Reference\n", encoding="utf-8")
            entries.append(dict(id=f"f{i}", label=f"File {i}", kind="file", path=str(path),
                                project=projects[i % len(projects)]["id"]))
        state = dict(version=1, layout="overview", entries=entries, projects=projects,
                     selected="f0", group_projects=True, project_filter="p0")
        (scene.state / "previews.json").write_text(json.dumps(state), encoding="utf-8")
        scene.start()
        scene.rpc(dict(method="show"))
        time.sleep(.75)
        rows = []
        for i in range(samples + 4):
            group = f"p{1 - i % 2}"
            before = time.monotonic_ns()
            scene.rpc(dict(method="layout", layout="overview", project_filter=group))
            elapsed = (time.monotonic_ns() - before) / 1e6
            info = scene.rpc(dict(method="list"))
            view = info["presentation"]
            assert info["project_filter"] == group and view["overview"]["items"] == 9
            assert len(info["entries"]) == count and info["active"] == 0
            assert info["watched_files"] >= (1 if shared else count) and info["watched_directories"]
            if i >= 4:
                save = info["performance"].get("save", {})
                sample = dict(rpc_ms=elapsed, registry_bytes=(scene.state / "previews.json").stat().st_size,
                              **info["performance"]["reconcile"])
                if save:
                    sample.update(save_ms=save["total_ms"], encode_ms=save["encode_ms"],
                                  reused=save["reused_entries"])
                rows.append(sample)
        scene.rpc(dict(method="hide"))
        hidden = scene.rpc(dict(method="list"))
        assert hidden["watched_files"] == hidden["watched_directories"] == hidden["active"] == 0
        return rows
    finally:
        scene.doCleanups()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, nargs="+")
    parser.add_argument("--projects", type=int, default=300)
    parser.add_argument("--samples", type=int, default=16)
    parser.add_argument("--shared", action="store_true", help="Register one shared source across the whole library")
    options = parser.parse_args()
    if not 2 <= options.projects <= 400 or not 2 <= options.samples <= 200:
        parser.error("Use 2..400 projects and 2..200 measured switches")
    if not os.getenv("DISPLAY") or os.getenv("DISPLAY") != os.getenv("ASSET_PREVIEW_TEST_XDISPLAY"):
        parser.error("Run under tools/offscreen.sh")
    os.environ["ASSET_PREVIEW_FILES_NATIVE"] = "1"
    for binary in options.binary:
        values = measure(binary, options.projects * 9, options.shared, options.samples)
        print(json.dumps(dict(binary=str(binary), projects=options.projects, shared=options.shared,
                              median={k: statistics.median(r[k] for r in values) for k in values[0]},
                              samples=values)), flush=True)

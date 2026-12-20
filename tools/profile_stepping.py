#!/usr/bin/env python3
"""Measure keyboard-to-image latency on a private Gamescope X display."""
import argparse
import ctypes
import json
import math
import os
from pathlib import Path
import statistics
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from files_integration import FilesIntegration
from integration import XInput, png


def sampler(keys, x, y):
    lib = keys.x
    pointer, number, integer = ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int
    lib.XGetImage.argtypes = [pointer, number, integer, integer, ctypes.c_uint, ctypes.c_uint, number, integer]
    lib.XGetImage.restype = pointer
    lib.XGetPixel.argtypes = [pointer, integer, integer]
    lib.XGetPixel.restype = number
    lib.XDestroyImage.argtypes = [pointer]

    def read():
        image = lib.XGetImage(keys.display, keys.window, x, y, 1, 1, number(-1), 2)
        if not image:
            raise RuntimeError("Cannot sample the private application window")
        try:
            return lib.XGetPixel(image, 0, 0) & 0xffffff
        finally:
            lib.XDestroyImage(image)

    return read


def run(binary, layout, options):
    os.environ.update(ASSET_PREVIEW_BINARY=str(binary.resolve()), ASSET_PREVIEW_FILES_NATIVE="1",
                      ASSET_PREVIEW_TEST_NULL_AUDIO="1", QT_QPA_PLATFORM="xcb", QT_XCB_NO_XI2="1")
    scene = FilesIntegration()
    keys = None
    try:
        scene.setUp()
        scene.stop()
        count, steps = options.entries, options.steps
        root = scene.root / "assets"
        root.mkdir()
        projects, entries, colors = [], [], []
        width = max(steps + 1, 10)
        for i in range(count):
            group = 0 if i < width else 1 + (i - width) // 9
            if len(projects) == group:
                projects.append(dict(id=f"p{group}", label=f"Group {group}", current=f"f{i}"))
            path = root / f"Artwork {i}.png"
            if i <= steps:
                color = (210, 45 + i, 75) if i % 2 else (35, 110 + i, 205)
                png(path, color, options.size)
                colors.append(color[0] << 16 | color[1] << 8 | color[2])
            else:
                os.link(root / "Artwork 0.png", path)
            entries.append(dict(id=f"f{i}", label=path.name, path=str(path), kind="image",
                                project=f"p{group}", viewed=options.viewed))
        registry = scene.state / "previews.json"
        registry.write_text(json.dumps(dict(version=1, projects=projects, entries=entries,
                                            layout=layout, selected="f0", group_projects=True)))
        scene.start()
        scene.rpc(dict(method="show"))
        time.sleep(.8)
        keys = XInput(scene.rpc)
        state = scene.rpc(dict(method="list"))
        assert len(state["entries"]) == count and state["selected"] == "f0"
        viewport = state["entries"][0]["viewport"]
        read = sampler(keys, viewport["x"] + viewport["width"] // 2,
                       viewport["y"] + viewport["height"] // 2)

        def displayed(i):
            deadline = time.monotonic() + 10
            while True:
                rgb = read()
                if all(abs(((rgb >> shift) & 255) - ((colors[i] >> shift) & 255)) <= 2 for shift in (16, 8, 0)):
                    return
                if time.monotonic() > deadline:
                    raise AssertionError(f"Expected f{i} ({colors[i]:06x}), got {rgb:06x}, "
                                         f"selected {scene.rpc(dict(method='list'))['selected']}")
                time.sleep(.001)

        displayed(0)
        for direction, targets in (("Right", range(1, steps + 1)), ("Left", range(steps - 1, -1, -1))):
            samples = []
            for i in targets:
                start = time.monotonic_ns()
                keys.press(direction)
                displayed(i)
                samples.append(round((time.monotonic_ns() - start) / 1e6, 3))
            state = scene.rpc(dict(method="list"))
            assert state["selected"] == f"f{i}" and state["active"] == 1
            assert json.loads(registry.read_text())["selected"] == f"f{i}"
            print(json.dumps(dict(build=binary.parent.name, layout=layout, entries=count,
                                  size=options.size, initially_viewed=options.viewed,
                                  key=direction, median_ms=round(statistics.median(samples), 2),
                                  p95_ms=sorted(samples)[math.ceil(.95 * len(samples)) - 1],
                                  samples=samples, timing=state.get("performance"))), flush=True)
        scene.rpc(dict(method="hide"))
        assert not scene.rpc(dict(method="list"))["active"]
    finally:
        if keys:
            keys.close()
        scene.doCleanups()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, nargs="+")
    parser.add_argument("--entries", type=int, default=2700)
    parser.add_argument("--steps", type=int, default=12)
    parser.add_argument("--size", type=int, default=384)
    parser.add_argument("--viewed", action="store_true")
    parser.add_argument("--layout", choices=["single", "gallery"])
    options = parser.parse_args()
    if not os.getenv("DISPLAY") or os.environ["DISPLAY"] != os.getenv("ASSET_PREVIEW_TEST_XDISPLAY"):
        parser.error("Use tools/offscreen.sh")
    if not 2 <= options.steps <= 64 or not options.steps < options.entries <= 3200 or not 32 <= options.size <= 2048:
        parser.error("Choose 2–64 steps, more entries than steps up to 3200, and 32–2048 pixels")
    for key in ("CODEX_THREAD_ID", "CODEX_SESSION_ID", "ANTIGRAVITY_CONVERSATION_ID", "CLAUDECODE", "ASSET_PREVIEW_AGENT"):
        os.environ.pop(key, None)
    for binary in options.binary:
        for layout in ([options.layout] if options.layout else ["gallery", "single"]):
            with tempfile.TemporaryDirectory(prefix="ap-steps-") as cache:
                os.environ.update(ASSET_PREVIEW_SMALL_CACHE=str(Path(cache) / "small"),
                                  ASSET_PREVIEW_TEXTURE_CACHE=str(Path(cache) / "textures"))
                run(binary, layout, options)

"""Exercise the desktop binary and real IPC without touching a user's library."""
import argparse
import contextlib
import importlib.machinery
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
loader = importlib.machinery.SourceFileLoader("desktop_client", str(ROOT / "bin/asset-preview"))
spec = importlib.util.spec_from_loader(loader.name, loader)
client = importlib.util.module_from_spec(spec)
loader.exec_module(client)


def until(condition, description):
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        if value := condition():
            return value
        time.sleep(.08)
    raise AssertionError(f"Timed out waiting for {description}")


def exercise(binary, profile, root, launcher):
    for key in list(os.environ):
        if key.startswith(("CODEX_", "ANTIGRAVITY_", "ASSET_PREVIEW_")) or key == "CLAUDECODE":
            del os.environ[key]
    os.environ.update(QT_QPA_PLATFORM="offscreen",
                      ASSET_PREVIEW_RUNTIME_DIR=str(root / "ipc é"),
                      ASSET_PREVIEW_STATE_DIR=str(root / "state café"),
                      ASSET_PREVIEW_SMALL_CACHE=str(root / "small"),
                      ASSET_PREVIEW_TEXTURE_CACHE=str(root / "textures"))
    features = json.loads(subprocess.check_output([binary, "--capabilities"], timeout=15))
    assert features["profile"] == profile and "image" in features["kinds"]
    assert ("model" in features["kinds"]) == (profile == "desktop")
    subprocess.run([binary, "--check-backends"], check=True, timeout=35)
    path = root / "Étude 作品 01.txt"
    path.write_text("First version", encoding="utf-8")
    second = root / "Notes 02.md"
    second.write_text("# Notes\n", encoding="utf-8")

    def rpc(method, **arguments):
        return client.rpc(dict(method=method, **arguments), timeout=10)

    def state():
        return rpc("list")

    def visible_file():
        current = state()
        return current["window_visible"] and current["active"] == 1 and current["entries"][0].get("metrics", {}).get("loads", 0)

    def launch(*paths):
        return subprocess.Popen([binary, "--desktop", *paths], stdin=subprocess.DEVNULL)

    def ready():
        if process.poll() is not None:
            raise AssertionError(f"Desktop service exited with {process.returncode}")
        return client.running(timeout=.5)

    def shutdown():
        if process.poll() is None:
            with contextlib.suppress(OSError, RuntimeError):
                rpc("quit")
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)
        assert process.returncode == 0, process.returncode

    registry = Path(os.environ["ASSET_PREVIEW_STATE_DIR"]) / "previews.json"
    process = launch(path)
    try:
        until(ready, "private service")
        assert rpc("ping")["pid"] == process.pid
        assert rpc("capabilities")["profile"] == profile
        initial = state()
        assert len(initial["entries"]) == 1 and initial["window_visible"]
        assert os.path.samefile(initial["entries"][0]["path"], path)
        rpc("layout", layout="single")
        loads = until(visible_file, "text view")
        for index in range(3):
            replacement = root / "pending.txt"
            replacement.write_text(f"Revision {index}: " + "x" * (index + 1), encoding="utf-8")
            if index == 1:
                path.unlink()
                until(lambda: state()["watched_files"] == 0, "dropped file subscription")
            replacement.replace(path)
            until(lambda: (visible_file() or 0) > loads, "reload and reattach")
            loads = visible_file()
        rpc("theme", mode="dark")
        first = json.loads(registry.read_text(encoding="utf-8"))
        rpc("theme", mode="light")
        updated = json.loads(registry.read_text(encoding="utf-8"))
        assert updated["theme"] == "light" and updated["entries"] == first["entries"]
        assert state()["performance"]["save"]["reused_entries"]
        rpc("hide")
        assert not state()["watched_files"] and not state()["watched_directories"]
        subprocess.run([binary, "--desktop", second, path], check=True, timeout=15)
        current = until(lambda: s if (s := state())["window_visible"] else None, "forwarded open")
        assert len(current["entries"]) == 2 and current["pid"] == process.pid
        after = json.loads(registry.read_text(encoding="utf-8"))
        assert len(after["entries"]) == 2 and os.path.samefile(after["entries"][1]["path"], second)
        assert current["selected"] == initial["selected"]
        if launcher:
            rpc("hide")
            subprocess.run([launcher, second], check=True, timeout=15)
            current = until(lambda: s if (s := state())["window_visible"] else None, "native file drop")
            assert current["pid"] == process.pid and len(current["entries"]) == 2
            assert current["selected"] != initial["selected"]
            subprocess.run([launcher, path], check=True, timeout=15)
            until(lambda: state()["selected"] == initial["selected"], "native Unicode file drop")
        if profile == "core":
            try:
                rpc("open", paths=[str(root / "unsupported.glb")])
            except RuntimeError as error:
                assert "full desktop" in str(error)
            else:
                raise AssertionError("Core registered unsupported content")
            assert len(state()["entries"]) == 2
    finally:
        shutdown()

    saved = json.loads(registry.read_text(encoding="utf-8"))
    assert len(saved["entries"]) == 2 and saved["selected"] == initial["selected"]
    if profile == "core":
        saved["entries"].append(dict(id="rich", label="3D scene", kind="model", path=str(root / "scene.glb")))
        registry.write_text(json.dumps(saved), encoding="utf-8")
    process = launch()
    try:
        until(ready, "restart")
        restored = state()
        assert restored["window_visible"] and len(restored["entries"]) == (3 if profile == "core" else 2)
        assert restored["selected"] == initial["selected"]
        if profile == "core":
            rpc("layout", layout="single")
            rpc("select", id="rich")
            last = state()["entries"][-1]
            assert last["kind"] == "model" and "unavailable" in last["status"] and not last["builds"], last
            rpc("select", id=initial["selected"])
            assert json.loads(registry.read_text(encoding="utf-8"))["entries"][-1]["id"] == "rich"
    finally:
        shutdown()
    print("Desktop startup, Unicode paths, reattachment, forwarding and restoration passed", features)


if __name__ == "__main__":
    # The Linux peer check reads the process's initial environment. Start the
    # private fixture without publisher markers before opening its own service.
    markers = {"CODEX_THREAD_ID", "CODEX_SESSION_ID", "ANTIGRAVITY_CONVERSATION_ID", "CLAUDECODE", "ASSET_PREVIEW_AGENT"}
    if markers.intersection(os.environ):
        clean = {key: value for key, value in os.environ.items() if key not in markers}
        sys.exit(subprocess.call([sys.executable, "-B", *sys.argv], env=clean))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--launcher", type=Path, help="Exercise the packaged Windows GUI launcher")
    parser.add_argument("binary", type=Path)
    parser.add_argument("--profile", required=True, choices=["core", "desktop"])
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="ap-start-", dir=None if sys.platform == "win32" else "/tmp") as tmp:
        exercise(options.binary.resolve(), options.profile, Path(tmp), options.launcher)

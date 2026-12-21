#!/usr/bin/env python3
"""Build the standalone Pages demo with the host's LLVM tools."""
import argparse
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SITE = ROOT / "site"
ART = ("rover", "observatory", "radio", "skiff", "greenhouse", "camera", "sub", "beacon", "compass")
EXPORTS = ("input", "capacity", "rank", "columns", "gap", "projectColumns", "fit", "zoom", "pan")


def build(output):
    if output.exists() and any(output.iterdir()):
        raise SystemExit(f"Use an empty output directory: {output}")
    linker = shutil.which("wasm-ld")
    if not linker:
        candidates = sorted(Path("/usr/bin").glob("wasm-ld-[0-9]*"))
        if not candidates:
            raise SystemExit("This build requires LLVM's wasm-ld on PATH")
        linker = str(candidates[-1])
    output.mkdir(parents=True, exist_ok=True)
    subprocess.run([
        "clang++", "--target=wasm32", "-std=c++20", "-Oz", "-ffreestanding", "-nostdlib",
        "-fno-exceptions", "-fno-rtti", f"-fuse-ld={linker}", "-Wl,--no-entry",
        "-Wl,--strip-all", "-Wl,--export-memory", *(f"-Wl,--export={name}" for name in EXPORTS),
        str(ROOT / "src/web_demo.cpp"), "-o", str(output / "preview.wasm"),
    ], check=True)
    # Keep the browser module and its Wasm interface in step across deployments.
    version = sha256()
    for path in (SITE / "demo.js", SITE / "style.css", ROOT / "src/preview_core.h",
                 ROOT / "src/web_demo.cpp", Path(__file__)):
        version.update(path.read_bytes())
    html = (SITE / "index.html").read_text(encoding="utf-8")
    for name in ("style.css", "demo.js"):
        shutil.copyfile(SITE / name, output / name)
        html = html.replace(f'"{name}"', f'"{name}?v={version.hexdigest()[:12]}"')
    (output / "index.html").write_text(html, encoding="utf-8")
    shutil.copyfile(ROOT / "icon.svg", output / "icon.svg")
    (output / "art").mkdir()
    for name in ART:
        path = Path("art") / f"{name}.webp"
        shutil.copyfile(SITE / path, output / path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    build(parser.parse_args().output)

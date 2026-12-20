#!/usr/bin/env python3
"""Create a portable Windows x86_64 release bundle from an MSYS2 UCRT64 build."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile

PYTHON_EMBED_VERSION = "3.12.10"
PYTHON_EMBED_URL = f"https://www.python.org/ftp/python/{PYTHON_EMBED_VERSION}/python-{PYTHON_EMBED_VERSION}-embed-amd64.zip"
PYTHON_EMBED_SHA256 = "4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3"

ROOT = Path(__file__).resolve().parents[1]


def sha256_file(path: Path) -> str:
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def norm_msys_path(raw: str, msys_root: Path) -> Path | None:
    text = raw.strip().strip('"')
    if not text or text.lower() == "not found":
        return None
    if re.match(r"^[A-Za-z]:[\\/]", text):
        return Path(text)
    if text.startswith("/"):
        # Handle /c/... or /ucrt64/... MSYS2 paths.
        parts = text.strip("/").split("/")
        if len(parts) >= 2 and len(parts[0]) == 1 and parts[0].isalpha():
            return Path(f"{parts[0].upper()}:/" + "/".join(parts[1:]))
        return msys_root / text.lstrip("/")
    return None


def resolve_dll_closure(targets: list[Path], ucrt_bin: Path, msys_root: Path) -> list[Path]:
    ucrt_bin_resolved = ucrt_bin.resolve()
    ucrt_bin_lower = str(ucrt_bin_resolved).lower()
    seen: set[str] = set()
    dlls: list[Path] = []
    pending = list(targets)
    visited_inputs: set[str] = set()

    while pending:
        item = pending.pop()
        key = str(item.resolve()).lower()
        if key in visited_inputs:
            continue
        visited_inputs.add(key)
        env = os.environ.copy()
        env["PATH"] = f"{ucrt_bin_resolved}{os.pathsep}{item.parent.resolve()}{os.pathsep}{env.get('PATH', '')}"
        # Inspect direct imports only and recurse over /ucrt64/bin DLLs in Python so we
        # never traverse into Windows System32 internal delay-loaded stubs.
        result = subprocess.run(["ntldd", str(item)], text=True, capture_output=True, env=env, check=False)
        if result.returncode != 0:
            raise RuntimeError(f"ntldd failed for {item}: {result.stderr or result.stdout}")
        for line in result.stdout.splitlines():
            if "not found" in line.lower():
                dll_name = line.strip().split("=>", 1)[0].strip()
                # Ignore Windows API-set virtual DLLs that ntldd may report unresolved.
                if dll_name.lower().startswith(("api-ms-", "ext-ms-")):
                    continue
                raise RuntimeError(f"Unresolved DLL dependency for {item}: {line.strip()}")
            match = re.search(r"=>\s+(.+?)\s+\(0x[0-9a-fA-F]+\)", line)
            if not match:
                continue
            resolved = norm_msys_path(match.group(1), msys_root)
            if resolved is None or not resolved.is_file():
                continue
            real = resolved.resolve()
            if not str(real).lower().startswith(ucrt_bin_lower):
                continue
            lower = str(real).lower()
            if lower not in seen:
                seen.add(lower)
                dlls.append(real)
                pending.append(real)
    return sorted(dlls, key=lambda p: p.name.lower())


def pacman_owners(paths: list[Path], ucrt_root: Path) -> tuple[dict[str, str], dict[str, str]]:
    dll_packages: dict[str, str] = {}
    packages: dict[str, str] = {}
    if not paths:
        return dll_packages, packages
    # Query pacman with POSIX-style /ucrt64/... paths in chunks.
    posix_map: dict[str, Path] = {}
    ucrt_resolved = ucrt_root.resolve()
    for p in paths:
        try:
            rel = p.resolve().relative_to(ucrt_resolved).as_posix()
            posix_map[f"/ucrt64/{rel}"] = p
        except ValueError:
            continue
    posix_list = sorted(posix_map)
    for start in range(0, len(posix_list), 64):
        chunk = posix_list[start:start + 64]
        result = subprocess.run(["pacman", "-Qo", *chunk], text=True, capture_output=True, check=False)
        for line in result.stdout.splitlines():
            match = re.match(r"^(.+?) is owned by (\S+) (\S+)$", line.strip())
            if not match:
                continue
            file_path, pkg, version = match.groups()
            owner = posix_map.get(file_path)
            if owner is not None:
                dll_packages[owner.name] = f"{pkg}={version}"
            packages[pkg] = version
    return dll_packages, packages


def download_python_embed(cache_dir: Path, dest: Path) -> None:
    cache_dir.mkdir(parents=True, exist_ok=True)
    archive = cache_dir / f"python-{PYTHON_EMBED_VERSION}-embed-amd64.zip"
    if not archive.is_file():
        urllib.request.urlretrieve(PYTHON_EMBED_URL, archive)
    actual = sha256_file(archive)
    if actual != PYTHON_EMBED_SHA256:
        raise RuntimeError(f"Python embeddable SHA256 mismatch: expected {PYTHON_EMBED_SHA256}, got {actual}")
    dest.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive) as zf:
        zf.extractall(dest)


def copy_licenses(packages: dict[str, str], ucrt_root: Path, bundle: Path) -> None:
    licenses = bundle / "licenses"
    licenses.mkdir(parents=True, exist_ok=True)
    py_license = bundle / "python/LICENSE.txt"
    if py_license.is_file():
        (licenses / "python").mkdir(exist_ok=True)
        shutil.copy2(py_license, licenses / "python/LICENSE.txt")
    msys_licenses = ucrt_root / "share/licenses"
    if msys_licenses.is_dir():
        for pkg in sorted(packages):
            short = pkg.removeprefix("mingw-w64-ucrt-x86_64-")
            for candidate in (msys_licenses / short, msys_licenses / pkg):
                if candidate.is_dir():
                    shutil.copytree(candidate, licenses / short, dirs_exist_ok=True)
                    break


def main() -> int:
    parser = argparse.ArgumentParser(description="Build a portable Windows x86_64 bundle and ZIP.")
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--ucrt-root", type=Path, default=Path(os.environ.get("MINGW_PREFIX", "C:/msys64/ucrt64")))
    parser.add_argument("--msys-root", type=Path, default=Path("C:/msys64"))
    parser.add_argument("--cache-dir", type=Path, default=Path(os.environ.get("TEMP", ".")) / "asset-preview-win-cache")
    parser.add_argument("--source-commit", default=os.environ.get("GITHUB_SHA", "unknown"))
    args = parser.parse_args()

    build_dir = args.build_dir.resolve()
    out_dir = args.out_dir.resolve()
    ucrt_root = args.ucrt_root.resolve()
    ucrt_bin = ucrt_root / "bin"
    version = (ROOT / "VERSION").read_text(encoding="utf-8").strip()

    bundle = out_dir / "asset-preview"
    if bundle.exists():
        shutil.rmtree(bundle)
    bundle.mkdir(parents=True, exist_ok=True)
    (bundle / "bin").mkdir()
    (bundle / "build").mkdir()

    for name in ("README.md", "VERSION", "LICENSE", "THIRD_PARTY_NOTICES.md", "icon.svg"):
        shutil.copy2(ROOT / name, bundle / name)
    for folder in ("docs", "vendored", "skills", "examples"):
        shutil.copytree(ROOT / folder, bundle / folder, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
    shutil.copy2(ROOT / "bin/asset-preview", bundle / "bin/client.py")

    for launcher in ("asset-preview.exe", "AssetPreview.exe"):
        src_launcher = build_dir / launcher
        if not src_launcher.is_file():
            raise RuntimeError(f"Missing Windows launcher: {src_launcher}")
        shutil.copy2(src_launcher, bundle / launcher)

    roots: list[Path] = []
    required_bins = ["asset-preview-server.exe", "asset-preview-f3d.dll", "asset-preview-mpv.dll"]
    optional_bins = ["asset-preview-inspection.dll"]
    for name in required_bins:
        src_bin = build_dir / name
        if not src_bin.is_file():
            raise RuntimeError(f"Missing required build output: {src_bin}")
        dst = bundle / "build" / name
        shutil.copy2(src_bin, dst)
        roots.append(dst)
    for name in ("ffmpeg.exe", "ffprobe.exe"):
        target = bundle / "build" / name
        shutil.copy2(ucrt_bin / name, target)
        roots.append(target)
    for name in optional_bins:
        src_bin = build_dir / name
        if src_bin.is_file():
            dst = bundle / "build" / name
            shutil.copy2(src_bin, dst)
            roots.append(dst)
    manifest_src = build_dir / "backend-manifest.json"
    if manifest_src.is_file():
        shutil.copy2(manifest_src, bundle / "build/backend-manifest.json")

    # Copy dynamic F3D native/Assimp reader plugins if MSYS2 built them dynamically.
    # Skip unrelated optional format plugins (OpenVDB, USD, OCCT, Alembic, etc.) whose
    # optdepends are intentionally not installed.
    allowed_f3d_plugins = {"libf3d-plugin-native.dll", "libf3d-plugin-assimp.dll"}
    for plugin_dir in (ucrt_bin, ucrt_root / "lib", ucrt_root / "lib/f3d"):
        if not plugin_dir.is_dir():
            continue
        for plugin in plugin_dir.glob("libf3d-plugin-*.dll"):
            if plugin.name.lower() not in allowed_f3d_plugins:
                continue
            dst = bundle / "build" / plugin.name
            if not dst.exists():
                shutil.copy2(plugin, dst)
                roots.append(dst)

    # Copy Qt 6 plugins next to asset-preview-server.exe and bind them with qt.conf.
    qt_plugins = ucrt_root / "share/qt6/plugins"
    plugin_groups = {
        "platforms": {"qwindows.dll", "qoffscreen.dll"},
        "imageformats": None,
        "iconengines": {"qsvgicon.dll"},
        "styles": None,
    }
    for group, allow in plugin_groups.items():
        src_group = qt_plugins / group
        if not src_group.is_dir():
            continue
        dst_group = bundle / "build" / group
        dst_group.mkdir(parents=True, exist_ok=True)
        for plugin in sorted(src_group.glob("*.dll")):
            if allow is not None and plugin.name.lower() not in allow:
                continue
            dst = dst_group / plugin.name
            shutil.copy2(plugin, dst)
            roots.append(dst)
    for plugin in ("platforms/qwindows.dll", "platforms/qoffscreen.dll", "iconengines/qsvgicon.dll"):
        if not (bundle / "build" / plugin).is_file():
            raise RuntimeError(f"Missing required Qt plugin: {plugin}")
    (bundle / "build/qt.conf").write_text("[Paths]\nPlugins=.\n", encoding="utf-8")

    # Resolve and copy the full MSYS2 UCRT64 DLL closure.
    dlls = resolve_dll_closure(roots, ucrt_bin, args.msys_root)
    for dll in dlls:
        dst = bundle / "build" / dll.name
        if not dst.exists():
            shutil.copy2(dll, dst)

    download_python_embed(args.cache_dir, bundle / "python")
    dll_owners, packages = pacman_owners(dlls, ucrt_root)
    copy_licenses(packages, ucrt_root, bundle)

    (bundle / "build-info.json").write_text(
        json.dumps(
            {
                "version": version,
                "source_commit": args.source_commit,
                "platform": "windows-x86_64",
                "python_embed": PYTHON_EMBED_VERSION,
                "inspection": (bundle / "build/asset-preview-inspection.dll").is_file(),
            },
            indent=2,
        ) + "\n",
        encoding="utf-8",
    )
    (bundle / "dependency-manifest.json").write_text(
        json.dumps(dll_owners, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    (bundle / "msys2-packages.txt").write_text(
        "\n".join(f"{pkg}={ver}" for pkg, ver in sorted(packages.items())) + "\n", encoding="utf-8"
    )

    release_dir = out_dir / "release"
    release_dir.mkdir(parents=True, exist_ok=True)
    archive = release_dir / f"asset-preview-{version}-windows-x86_64.zip"
    if archive.exists():
        archive.unlink()
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for file_path in sorted(bundle.rglob("*")):
            if file_path.is_file():
                zf.write(file_path, file_path.relative_to(out_dir).as_posix())
    (release_dir / "SHA256SUMS.windows").write_text(f"{sha256_file(archive)}  {archive.name}\n", encoding="utf-8")
    print(f"Created {archive} ({archive.stat().st_size / (1024 * 1024):.1f} MiB, {len(dlls)} DLLs)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

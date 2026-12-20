#!/usr/bin/env python3
"""Rebuild the native icon containers from the project's root SVG with librsvg."""
from pathlib import Path
import struct
import subprocess

HERE = Path(__file__).resolve().parent


def main():
    images = {}
    for edge in (16, 24, 32, 48, 64, 128, 256, 512, 1024):
        images[edge] = subprocess.check_output(["rsvg-convert", "-w", str(edge), "-h", str(edge), HERE.parent / "icon.svg"])
    for density, edge in (("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192)):
        folder = HERE / "android/res" / f"mipmap-{density}"
        folder.mkdir(parents=True, exist_ok=True)
        output = folder / "ic_launcher.png"
        subprocess.run(["rsvg-convert", "-w", str(edge), "-h", str(edge), "-o", output,
                        HERE.parent / "icon.svg"], check=True)
    icon = HERE / "ios/Assets.xcassets/AppIcon.appiconset/AppIcon.png"
    subprocess.run(["rsvg-convert", "-w", "1024", "-h", "1024", "--background-color=#141416",
                    "-o", icon, HERE.parent / "icon.svg"], check=True)
    chunks = b""
    for edge, tag in ((16, b"icp4"), (32, b"icp5"), (64, b"icp6"), (128, b"ic07"),
                      (256, b"ic08"), (512, b"ic09"), (1024, b"ic10")):
        image = images[edge]
        chunks += struct.pack(">4sI", tag, len(image) + 8) + image
    (HERE / "macos/AssetPreview.icns").write_bytes(struct.pack(">4sI", b"icns", len(chunks) + 8) + chunks)
    sizes = [edge for edge in images if edge <= 256]
    header = struct.pack("<HHH", 0, 1, len(sizes))
    offset = 6 + 16 * len(sizes)
    frames = b""
    for edge in sizes:
        frame = images[edge]
        header += struct.pack("<BBBBHHII", edge % 256, edge % 256, 0, 0, 1, 32, len(frame), offset + len(frames))
        frames += frame
    (HERE / "windows/AssetPreview.ico").write_bytes(header + frames)


if __name__ == "__main__":
    main()

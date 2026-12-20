"""Check launcher defaults and package metadata without a running viewer."""
import json
import os
from pathlib import Path
import plistlib
import struct
import unittest
from unittest.mock import patch

from desktop_startup import client, ROOT


class Locations(unittest.TestCase):
    def test_macos(self):
        if os.name == "nt":
            self.skipTest("Unix paths")
        with patch.dict(os.environ, {"HOME": "/tmp/Éditeur", "WAYLAND_DISPLAY": "ignored"}, clear=True), \
                patch.object(client, "IS_MAC", True):
            runtime, state = client.locations()
            self.assertEqual(runtime, Path("/tmp") / f"asset-preview-{os.getuid()}")
            self.assertEqual(state, Path("/tmp/Éditeur/Library/Application Support/Asset Preview"))
            self.assertEqual(client.socket_endpoint(runtime), str(runtime / "preview.sock"))
            self.assertNotIn("QT_QPA_PLATFORM", client.viewer_environment())
            self.assertEqual(client.server_binary(), ROOT / "build/Asset Preview.app/Contents/MacOS/Asset Preview")

    def test_windows(self):
        root = Path.cwd() / "App Data" / "Études"
        with patch.dict(os.environ, {"USERPROFILE": str(root), "LOCALAPPDATA": str(root)}, clear=True), \
                patch.object(client, "IS_WINDOWS", True), patch.object(client, "IS_MAC", False):
            runtime, state = client.locations()
            self.assertEqual(runtime, root / "AssetPreview/runtime")
            self.assertEqual(state, root / "AssetPreview/state")
            self.assertTrue(client.socket_endpoint(runtime).startswith("\\\\.\\pipe\\asset-preview-"))
            self.assertEqual(client.socket_endpoint(runtime), client.socket_endpoint(Path(str(runtime).upper())))
            self.assertNotIn("QT_QPA_PLATFORM", client.viewer_environment())
            self.assertEqual(client.server_binary().name, "asset-preview-server.exe")

    def test_overrides(self):
        root = Path.cwd() / "Étude 作品"
        runtime, state = root / "runtime", root / "state"
        with patch.dict(os.environ, ASSET_PREVIEW_RUNTIME_DIR=str(runtime),
                        ASSET_PREVIEW_STATE_DIR=str(state), QT_QPA_PLATFORM="offscreen"):
            self.assertEqual(client.locations(), (runtime, state))
            self.assertEqual(client.viewer_environment()["QT_QPA_PLATFORM"], "offscreen")
            self.assertEqual(client.parse_arguments(["capabilities"]).action, "capabilities")


class Packaging(unittest.TestCase):
    def test_profiles(self):
        presets = json.loads((ROOT / "CMakePresets.json").read_text(encoding="utf-8"))
        for item in presets["configurePresets"]:
            if not item.get("hidden"):
                self.assertEqual(item["name"], item["cacheVariables"]["ASSET_PREVIEW_PROFILE"])
        self.assertEqual({item["name"] for item in presets["buildPresets"]}, {"desktop", "core", "touch"})

    def test_macos_icon(self):
        directory = ROOT / "packaging/macos"
        metadata = plistlib.loads((directory / "Info.plist.in").read_bytes())
        self.assertEqual(metadata["CFBundleDocumentTypes"][0]["CFBundleTypeRole"], "Viewer")
        contents = (directory / metadata["CFBundleIconFile"]).read_bytes()
        self.assertEqual(struct.unpack_from(">4sI", contents), (b"icns", len(contents)))
        offset = 8
        while offset < len(contents):
            _, size = struct.unpack_from(">4sI", contents, offset)
            self.assertGreater(size, 8)
            self.assertEqual(contents[offset+8:offset+12], b"\x89PNG")
            offset += size
        self.assertEqual(offset, len(contents))

    def test_device_icons(self):
        root = ROOT / "packaging"
        apple = root / "ios/Assets.xcassets/AppIcon.appiconset"
        name = json.loads((apple / "Contents.json").read_text(encoding="utf-8"))["images"][0]["filename"]
        self.assertEqual(struct.unpack_from(">IIBB", (apple / name).read_bytes(), 16), (1024, 1024, 8, 2))
        for density, edge in (("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192)):
            content = (root / "android/res" / f"mipmap-{density}" / "ic_launcher.png").read_bytes()
            self.assertEqual(struct.unpack_from(">II", content, 16), (edge, edge))

    def test_windows_icon(self):
        contents = (ROOT / "packaging/windows/AssetPreview.ico").read_bytes()
        self.assertEqual(struct.unpack_from("<HHH", contents), (0, 1, 7))
        for i in range(7):
            edge, height, _, _, _, _, size, offset = struct.unpack_from("<BBBBHHII", contents, 6 + i*16)
            self.assertEqual(edge, height)
            self.assertEqual(contents[offset:offset+4], b"\x89PNG")
            self.assertEqual(struct.unpack_from(">I", contents, offset+16)[0], edge or 256)
            self.assertLessEqual(offset + size, len(contents))


if __name__ == "__main__":
    unittest.main()

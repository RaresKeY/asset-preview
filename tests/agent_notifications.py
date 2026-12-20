#!/usr/bin/env python3
"""Incoming agent sends and user navigation on a private native viewer."""
import ctypes
import json
import os
from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch

import files_integration
from integration import XInput, eventually, png


class AgentNotifications(unittest.TestCase):
    def setUp(self):
        self.viewer = files_integration.FilesIntegration()
        self.addCleanup(self.viewer.doCleanups)
        self.viewer.setUp()
        self.rpc = self.viewer.rpc

    def state(self):
        return self.rpc({"method": "list"})

    def image(self, name):
        path = self.viewer.root / (name + ".png")
        png(path)
        return str(path)

    def test_publication_and_navigation(self):
        first = self.image("first")
        second = self.image("second")
        third = self.image("third")
        # A Codex CLI send into an empty, hidden viewer creates an actionable notice.
        with patch.dict(self.viewer.environment, CODEX_THREAD_ID="00000000-0000-4000-8000-000000000004"):
            self.assertEqual(self.viewer.cli("add", first, "--project", "art", "--id", "a"), "a")
            self.viewer.cli("gui")
        state = self.state()
        self.assertTrue(state["protect_agent_view"])
        self.assertFalse(state["window_visible"])
        self.assertEqual((state["selected"], state["active"]), ("", 0))
        self.assertEqual(state["incoming"], [{"method": "zoom", "id": "a"}])
        self.viewer.stop()
        self.viewer.start()
        self.assertEqual(self.state()["selected"], "")
        self.assertEqual(self.state()["incoming"], state["incoming"])
        self.rpc({"method": "zoom", "id": "a"})
        self.rpc({"method": "layout", "layout": "projects", "project_filter": "art"})
        self.rpc({"method": "show"})
        eventually(lambda: self.viewer.row("a")["active"])
        before = self.state()

        def send(method, **params):
            return self.rpc({"method": method, "agent": True, **params})

        self.assertTrue(send("add", entry={"id": "b", "path": second, "project": "art"})["notified"])
        self.assertTrue(send("project", id="art", current="b")["deferred"])
        result = send("open", paths=[second, third, third])
        self.assertEqual(result["ids"][1], result["ids"][2])
        send("select", id="b", make_current=True)
        send("compare", ids=["a", "b"])
        send("layout", layout="gallery", project_filter="art")
        with self.assertRaises(RuntimeError):
            send("open", paths=[self.image("staged"), "broken"])
        with self.assertRaises(RuntimeError):
            send("remove", id="a")
        with self.assertRaises(RuntimeError):
            send("hide")
        with self.assertRaises(RuntimeError):
            send("quit")
        with self.assertRaises(RuntimeError):
            send("layout", layout="invalid")
        with self.assertRaises(RuntimeError):
            send("add", entry={"id": "a", "path": third})
        state = self.state()
        for key in ("selected", "layout", "comparison", "project_filter", "active", "window_visible"):
            self.assertEqual(state[key], before[key], key)
        self.assertEqual(next(p for p in state["projects"] if p["id"] == "art")["current"], "a")
        self.assertEqual(len(state["entries"]), 3)
        self.assertEqual([n["method"] for n in state["incoming"]], ["layout", "compare", "zoom", "zoom", "zoom"])
        self.assertEqual(state["incoming"][2]["id"], "b")
        # A connector using the socket directly also inherits its sender's agent identity.
        probe = "from files_integration import FilesIntegration as F; from pathlib import Path; import sys; v=F(); v.socket=Path(sys.argv[1]); print(v.rpc({'method':'zoom','id':'a'})['deferred'])"
        response = subprocess.check_output([sys.executable, "-c", probe, str(self.viewer.socket)],
                                          cwd=Path(__file__).parent, env=dict(self.viewer.environment, ASSET_PREVIEW_AGENT="1"), text=True)
        self.assertEqual(response.strip(), "True")
        self.rpc({"method": "remove", "id": "b"})
        self.assertTrue(all(n.get("id") != "b" and "b" not in n.get("ids", []) for n in self.state()["incoming"]))

    def test_background_open_preserves_overview_search(self):
        for name in ("wind", "wing", "sky"):
            self.rpc({"method": "add", "entry": {"id": name, "path": self.image(name)}})
        self.rpc({"method": "select", "id": "sky"})
        self.rpc({"method": "layout", "layout": "overview"})
        self.rpc({"method": "show"})
        controls = XInput(self.rpc)
        self.addCleanup(controls.close)
        controls.chord("Control_L", "f")
        for letter in "win":
            controls.press(letter)
        def matches():
            return [tile["id"] for tile in self.state()["presentation"]["overview"]["tiles"]]
        eventually(lambda: matches() == ["wind", "wing"])
        self.rpc({"method": "open", "agent": True, "paths": [self.image("cloud")]})
        controls.press("d")
        eventually(lambda: matches() == ["wind"])
        self.assertEqual(self.state()["selected"], "sky")
        self.assertEqual(self.state()["active"], 0)

    def test_ungrouped_pane_survives_publication_and_restart(self):
        self.rpc({"method": "add", "entry": {"id": "mine", "path": self.image("mine")}})
        self.rpc({"method": "layout", "layout": "projects"})
        self.rpc({"method": "show"})
        eventually(lambda: self.viewer.row("mine")["active"])
        self.rpc({"method": "open", "agent": True, "paths": [self.image("incoming")]})
        self.assertEqual(self.state()["projects"][0]["current"], "mine")
        self.assertTrue(self.viewer.row("mine")["active"])
        self.viewer.stop()
        self.viewer.start()
        self.assertEqual(self.state()["projects"][0]["current"], "mine")
        self.rpc({"method": "add", "entry": {"id": "chosen", "path": self.image("chosen")}})
        self.assertEqual(self.state()["projects"][0]["current"], "chosen")

    def test_inspection_offer(self):
        from inspection_fixture import write_fixture
        model = self.viewer.root / "model.glb"
        write_fixture(model)
        self.rpc({"method": "add", "entry": {"id": "mine", "path": self.image("mine")}})
        self.viewer.show("mine")
        self.rpc({"method": "add", "agent": True, "entry": {"id": "model", "path": str(model)}})
        request = {"method": "inspect", "action": "open", "id": "model", "variant": "assembly"}
        self.assertTrue(self.rpc(dict(request, agent=True))["deferred"])
        self.assertEqual(self.state()["incoming"][0], request)
        self.assertEqual(self.state()["selected"], "mine")
        self.assertFalse(self.viewer.row("model")["active"])
        self.assertFalse(self.viewer.row("model").get("inspection", {}).get("enabled"))

    def test_managed_restart_restores_visible_session(self):
        self.rpc({"method": "add", "entry": {"id": "mine", "path": self.image("mine"), "project": "art"}})
        self.viewer.show("mine")
        self.rpc({"method": "layout", "layout": "gallery", "project_filter": "art"})
        self.rpc({"method": "add", "agent": True, "entry": {"id": "pending", "path": self.image("pending")}})
        before = self.state()
        self.addCleanup(self.viewer.cli, "stop")
        with patch.dict(self.viewer.environment, ASSET_PREVIEW_AGENT="1"):
            self.viewer.cli("restart", "--if-running")
        after = self.state()
        self.assertNotEqual(before["pid"], after["pid"])
        for key in ("window_visible", "layout", "project_filter", "selected", "incoming", "protect_agent_view"):
            self.assertEqual(after[key], before[key], key)

    def test_bounded_queue(self):
        paths = [str(self.viewer.root / f"item-{i}.txt") for i in range(70)]
        result = self.rpc({"method": "open", "agent": True, "paths": paths})
        self.assertEqual([n["id"] for n in self.state()["incoming"]], list(reversed(result["ids"][-64:])))
        self.assertEqual(len(self.state()["entries"]), 70)

    def test_incoming_panel_bounds_navigation_and_footer(self):
        self.rpc({"method": "add", "entry": {"id": "mine", "path": self.image("mine")}})
        self.viewer.show("mine")
        controls = XInput(self.rpc)
        self.addCleanup(controls.close)
        controls.x.XResizeWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_uint, ctypes.c_uint]
        controls.x.XResizeWindow(controls.display, controls.window, 540, 380)
        controls.x.XFlush(controls.display)

        def view():
            return self.state()["presentation"]

        def panel():
            return view()["incoming_panel"]

        def click(box):
            controls.click(box["x"] + box["width"] // 2, box["y"] + box["height"] // 2)

        def show():
            click(view()["incoming_button"])
            eventually(lambda: panel()["visible"])
            return panel()

        eventually(lambda: view()["width"] == 540)
        original_bell = view()["incoming_button"]
        empty = show()
        self.assertEqual(empty["count"], 0)
        self.assertNotIn("dismiss_all", empty)
        click(view()["incoming_button"])
        eventually(lambda: not panel()["visible"])
        show()
        controls.press("Escape")
        eventually(lambda: not panel()["visible"])
        paths = [self.image("Long image name & details " + "X" * 65 + str(i)) for i in range(64)]
        ids = self.rpc({"method": "open", "agent": True, "paths": paths})["ids"]
        initial = show()
        self.assertEqual(initial["count"], 64)
        self.assertEqual(initial["list"]["height"] % 46, 0)
        self.assertIn(initial["list"]["height"] // 46, range(1, 7))
        self.assertEqual(original_bell, view()["incoming_button"])
        for axis, extent in (("x", "width"), ("y", "height")):
            self.assertGreaterEqual(initial[axis], 0)
            self.assertLessEqual(initial[axis] + initial[extent], view()[extent])
            for name in ("list", "open_all", "dismiss_all"):
                box = initial[name]
                self.assertGreater(box[axis], initial[axis])
                self.assertLess(box[axis] + box[extent], initial[axis] + initial[extent])
        self.assertLess(initial["list"]["y"] + initial["list"]["height"], initial["open_all"]["y"])
        controls.press("End")
        eventually(lambda: panel().get("current") == 63 and panel()["scroll"] > 0)
        self.assertEqual(initial["open_all"], panel()["open_all"])
        self.assertEqual(initial["dismiss_all"], panel()["dismiss_all"])
        controls.press("Return")
        eventually(lambda: self.state()["selected"] == ids[0])
        self.assertEqual(len(self.state()["incoming"]), 63)
        row = show()["list"]
        controls.click(row["x"] + 22, row["y"] + 21)
        eventually(lambda: self.state()["selected"] == ids[-1])
        click(show()["dismiss_all"])
        eventually(lambda: not self.state()["incoming"])
        self.assertEqual(len(self.state()["entries"]), 65)
        controls.chord("Control_L", "Shift_L", "t")
        eventually(lambda: len(self.state()["incoming"]) == 62)
        click(show()["open_all"])
        eventually(lambda: self.state()["overview_incoming_only"] and self.state()["layout"] == "gallery")

    def test_notification_menu_and_preference(self):
        self.rpc({"method": "add", "entry": {"id": "mine", "path": self.image("mine")}})
        self.viewer.show("mine")
        controls = XInput(self.rpc)
        self.addCleanup(controls.close)

        def send(name):
            self.rpc({"method": "add", "agent": True, "entry": {"id": name, "path": self.image(name)}})

        def menu():
            button = self.state()["presentation"]["incoming_button"]
            controls.click(button["x"] + button["width"] // 2, button["y"] + button["height"] // 2)
            eventually(lambda: self.state()["options_open"])

        where = self.state()["presentation"]["incoming_button"]
        send("first")
        self.assertEqual(self.state()["presentation"]["incoming_button"], where)
        send("second")
        menu()
        send("arrived-while-choosing")
        self.assertEqual(self.state()["selected"], "mine")
        self.assertTrue(self.state()["options_open"])
        controls.press("Down")
        controls.press("Return")
        eventually(lambda: self.state()["selected"] == "second")
        self.assertEqual([n["id"] for n in self.state()["incoming"]], ["arrived-while-choosing", "first"])
        menu()
        controls.press("d")
        eventually(lambda: not self.state()["incoming"])
        self.assertEqual(self.state()["selected"], "second")
        self.assertEqual(len(self.state()["entries"]), 4)
        controls.shortcut("s")
        eventually(lambda: self.state()["options_open"])
        controls.press("g")
        eventually(lambda: not self.state()["protect_agent_view"])
        self.viewer.stop()
        self.viewer.start()
        self.assertFalse(self.state()["protect_agent_view"])
        with patch.dict(self.viewer.environment, ASSET_PREVIEW_AGENT="1"):
            self.viewer.cli("open", self.viewer.root / "first.png")
        state = self.state()
        self.assertTrue(state["window_visible"])
        self.assertEqual(state["selected"], "first")
        self.assertEqual(state["incoming"], [])

    def test_incoming_filter_exclusivity_persistence_and_rollback(self):
        for key, project in (("seen", "alpha"), ("unseen", "alpha"), ("inc-1", "alpha"), ("inc-2", "beta"), ("inc-3", "alpha")):
            self.rpc({"method": "add", "entry": {"id": key, "path": self.image(key), "project": project}})
        self.viewer.show("seen")
        eventually(lambda: self.viewer.row("seen")["viewed"])
        # Queue incoming notices in order, including a comparison and duplicate reference.
        self.rpc({"method": "zoom", "agent": True, "id": "inc-1"})
        self.rpc({"method": "zoom", "agent": True, "id": "inc-2"})
        self.rpc({"method": "compare", "agent": True, "ids": ["inc-2", "inc-3"]})
        self.rpc({"method": "layout", "layout": "overview", "group_projects": False})

        # Simultaneous enabling of New only and Incoming only must be rejected.
        with self.assertRaises(RuntimeError):
            self.rpc({"method": "layout", "overview_unviewed_only": True, "overview_incoming_only": True})

        # Toggling one automatically disables the other.
        self.rpc({"method": "layout", "overview_unviewed_only": True})
        state = self.state()
        self.assertTrue(state["overview_unviewed_only"])
        self.assertFalse(state["overview_incoming_only"])

        self.rpc({"method": "layout", "overview_incoming_only": True})
        state = self.state()
        self.assertFalse(state["overview_unviewed_only"])
        self.assertTrue(state["overview_incoming_only"])
        self.assertEqual([t["id"] for t in state["presentation"]["overview"]["tiles"]], ["inc-1", "inc-2", "inc-3"])

        # CLI flags toggle the same mutually exclusive filters.
        self.viewer.cli("layout", "overview", "--new-only")
        state = self.state()
        self.assertTrue(state["overview_unviewed_only"])
        self.assertFalse(state["overview_incoming_only"])
        self.viewer.cli("layout", "overview", "--incoming-only")
        state = self.state()
        self.assertFalse(state["overview_unviewed_only"])
        self.assertTrue(state["overview_incoming_only"])

        # Persistence across restart preserves Incoming only and its order.
        self.viewer.stop()
        self.viewer.start()
        self.rpc({"method": "show"})
        state = self.state()
        self.assertTrue(state["overview_incoming_only"])
        self.assertFalse(state["overview_unviewed_only"])
        self.assertEqual([t["id"] for t in state["presentation"]["overview"]["tiles"]], ["inc-1", "inc-2", "inc-3"])

        # Rollback on failed save restores both filter flags and selection.
        registry = self.viewer.state / "previews.json"
        backup = self.viewer.state / "previews-backup.json"
        registry.rename(backup)
        registry.mkdir()
        try:
            with self.assertRaises(RuntimeError):
                self.rpc({"method": "layout", "overview_unviewed_only": True})
            with self.assertRaises(RuntimeError):
                self.rpc({"method": "zoom", "id": "seen"})
        finally:
            registry.rmdir()
            backup.replace(registry)
        state = self.state()
        self.assertTrue(state["overview_incoming_only"])
        self.assertFalse(state["overview_unviewed_only"])
        self.assertEqual(state["layout"], "overview")

        # Opening a non-incoming preview in Single clears Incoming only so arrows stay reachable.
        self.rpc({"method": "zoom", "id": "seen"})
        state = self.state()
        self.assertEqual(state["layout"], "single")
        self.assertEqual(state["selected"], "seen")
        self.assertFalse(state["overview_incoming_only"])

        # Corrupted state with both filters enabled is rejected on startup.
        self.viewer.stop()
        saved = json.loads(registry.read_text())
        saved["overview_unviewed_only"] = True
        saved["overview_incoming_only"] = True
        registry.write_text(json.dumps(saved))
        binary = os.environ.get("ASSET_PREVIEW_BINARY", str(files_integration.ROOT / "build/asset-preview-server"))
        check = subprocess.run([binary, "--socket", str(self.viewer.socket), "--state", str(self.viewer.state)],
                               env=self.viewer.environment, capture_output=True, text=True, timeout=5)
        self.assertNotEqual(check.returncode, 0)
        saved["overview_unviewed_only"] = False
        registry.write_text(json.dumps(saved))
        self.viewer.start()
        self.assertTrue(self.state()["overview_incoming_only"])

    def test_native_open_all_incoming_arrows_checkbox_and_dismiss(self):
        from inspection_fixture import write_fixture
        capture_dir = os.environ.get("ASSET_PREVIEW_INCOMING_CAPTURES")
        captures = Path(capture_dir) if capture_dir else self.viewer.root
        captures.mkdir(parents=True, exist_ok=True)

        def capture(name):
            path = captures / f"{name}.png"
            if path.exists():
                path.unlink()
            self.rpc({"method": "capture", "path": str(path)})
            return path

        self.rpc({"method": "theme", "mode": "dark"})
        self.rpc({"method": "add", "entry": {"id": "existing", "path": self.image("existing"), "project": "old"}})
        self.rpc({"method": "add", "entry": {"id": "unseen", "path": self.image("unseen"), "project": "old"}})
        self.viewer.show("existing")
        eventually(lambda: self.viewer.row("existing")["viewed"])

        summary = self.viewer.root / "01-summary.md"
        summary.write_text("# Incoming Batch\n\nFirst incoming preview (Markdown).\n")
        notes = self.viewer.root / "04-notes.txt"
        notes.write_text("Fourth incoming preview (plain text).\n")
        model = self.viewer.root / "05-mesh.glb"
        write_fixture(model)

        self.rpc({"method": "add", "agent": True, "entry": {"id": "inc-1", "path": str(summary), "label": "01 Summary", "project": "batch"}})
        self.rpc({"method": "add", "agent": True, "entry": {"id": "inc-2", "path": self.image("02-shot"), "label": "02 Shot", "project": "batch"}})
        self.rpc({"method": "add", "agent": True, "entry": {"id": "inc-3", "path": self.image("03-chart"), "label": "03 Chart", "project": "other"}})
        self.rpc({"method": "add", "agent": True, "entry": {"id": "inc-4", "path": str(notes), "label": "04 Notes", "project": "batch"}})
        self.rpc({"method": "add", "agent": True, "entry": {"id": "inc-5", "path": str(model), "label": "05 Mesh", "project": "batch"}})

        self.rpc({"method": "layout", "layout": "overview", "group_projects": True, "project_filter": ""})
        controls = XInput(self.rpc)
        self.addCleanup(controls.close)

        def click(box):
            controls.click(box["x"] + box["width"] // 2, box["y"] + box["height"] // 2)

        def tiles():
            return [t["id"] for t in self.state()["presentation"]["overview"]["tiles"]]

        # Mutually exclusive native clicks between New only and Incoming only in Overview.
        p = self.state()["presentation"]
        self.assertTrue(p["unviewed_filter"]["visible"])
        self.assertTrue(p["incoming_filter"]["visible"])
        self.assertFalse(p["unviewed_filter"]["checked"])
        self.assertFalse(p["incoming_filter"]["checked"])

        click(p["unviewed_filter"])
        eventually(lambda: self.state()["overview_unviewed_only"] and not self.state()["overview_incoming_only"])
        self.assertIn("unseen", tiles())
        self.assertNotIn("existing", tiles())

        click(self.state()["presentation"]["incoming_filter"])
        eventually(lambda: self.state()["overview_incoming_only"] and not self.state()["overview_unviewed_only"])
        self.assertEqual(set(tiles()), {"inc-1", "inc-2", "inc-3", "inc-4", "inc-5"})
        self.assertNotIn("unseen", tiles())
        self.assertTrue(self.state()["presentation"]["dismiss_incoming"]["visible"])
        capture("incoming-overview-desktop")

        # Verify narrow window keeps both checkboxes and dismiss button inside bounds.
        controls.x.XResizeWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_uint, ctypes.c_uint]
        controls.x.XResizeWindow(controls.display, controls.window, 520, 600)
        controls.x.XFlush(controls.display)
        narrow = eventually(lambda: self.state()["presentation"] if self.state()["presentation"]["width"] == 520 else None)
        for key in ("unviewed_filter", "incoming_filter", "dismiss_incoming"):
            box = narrow[key]
            self.assertTrue(box["visible"], key)
            self.assertLessEqual(box["x"] + box["width"], narrow["width"], (key, box, narrow["width"]))
        capture("incoming-overview-narrow")
        controls.x.XResizeWindow(controls.display, controls.window, 1000, 720)
        controls.x.XFlush(controls.display)
        eventually(lambda: self.state()["presentation"]["width"] == 1000)

        # Clicking New only unchecks Incoming only.
        click(self.state()["presentation"]["unviewed_filter"])
        eventually(lambda: self.state()["overview_unviewed_only"] and not self.state()["overview_incoming_only"])

        # Open all incoming via the top-right notifications menu ('a' mnemonic).
        button = self.state()["presentation"]["incoming_button"]
        click(button)
        eventually(lambda: self.state()["options_open"])
        controls.press("a")
        eventually(lambda: self.state()["layout"] == "gallery" and self.state()["overview_incoming_only"])
        state = self.state()
        self.assertFalse(state["overview_unviewed_only"])
        self.assertFalse(state["group_projects"])
        self.assertEqual(state["project_filter"], "")
        self.assertEqual(state["selected"], "inc-1")
        self.assertEqual(state["active"], 1)
        self.assertEqual(tiles(), ["inc-1", "inc-2", "inc-3", "inc-4", "inc-5"])
        self.assertTrue(state["presentation"]["incoming_filter"]["visible"])
        self.assertTrue(state["presentation"]["incoming_filter"]["checked"])
        self.assertFalse(state["presentation"]["unviewed_filter"]["visible"])
        eventually(lambda: self.viewer.row("inc-1").get("metrics", {}).get("loads", 0) > 0)
        capture("incoming-gallery-desktop")

        # Step forward through all 5 incoming items in exact arrival order with Right arrow,
        # spanning Markdown, images, plain text, and a real hardware-rendered 3D model.
        for expected in ("inc-2", "inc-3", "inc-4", "inc-5"):
            controls.press("Right")
            eventually(lambda e=expected: self.state()["selected"] == e and self.viewer.row(e).get("metrics", {}).get("loads", 0) > 0)
            self.assertEqual(self.state()["active"], 1)
        renderer = eventually(lambda: self.viewer.row("inc-5").get("metrics", {}).get("renderer"))
        self.assertFalse(any(word in renderer.lower() for word in ("llvmpipe", "softpipe", "software", "unknown")), renderer)

        # Clamped at the end and notices remained intact while stepping.
        controls.press("Right")
        self.assertEqual(self.state()["selected"], "inc-5")
        self.assertEqual(len(self.state()["incoming"]), 5)

        # Step backward through all 5 items with Left arrow.
        for expected in ("inc-4", "inc-3", "inc-2", "inc-1"):
            controls.press("Left")
            eventually(lambda e=expected: self.state()["selected"] == e and self.viewer.row(e).get("metrics", {}).get("loads", 0) > 0)
            self.assertEqual(self.state()["active"], 1)
        controls.press("Left")
        self.assertEqual(self.state()["selected"], "inc-1")

        # Single layout with Incoming only active also steps strictly through incoming items.
        self.rpc({"method": "layout", "layout": "single"})
        eventually(lambda: self.state()["layout"] == "single" and self.state()["overview_incoming_only"])
        controls.press("Right")
        eventually(lambda: self.state()["selected"] == "inc-2")
        controls.press("Left")
        eventually(lambda: self.state()["selected"] == "inc-1")

        # Return to Incoming Gallery; a background arrival appends live without stealing focus/selection.
        self.rpc({"method": "layout", "layout": "gallery"})
        eventually(lambda: self.state()["layout"] == "gallery")
        self.rpc({"method": "add", "agent": True, "entry": {"id": "inc-6", "path": self.image("06-late"), "label": "06 Late", "project": "batch"}})
        eventually(lambda: tiles() == ["inc-1", "inc-2", "inc-3", "inc-4", "inc-5", "inc-6"])
        self.assertEqual(self.state()["selected"], "inc-1")
        self.assertEqual(self.state()["active"], 1)

        # Escape from Incoming Gallery restores home Overview (all projects, grouped, Incoming cleared).
        controls.press("Escape")
        eventually(lambda: self.state()["layout"] == "overview" and not self.state()["overview_incoming_only"])
        state = self.state()
        self.assertTrue(state["group_projects"])
        self.assertEqual(state["project_filter"], "")
        self.assertEqual(state["active"], 0)

        # Re-open Incoming Gallery via menu and click the bar's Dismiss all button.
        click(self.state()["presentation"]["incoming_button"])
        eventually(lambda: self.state()["options_open"])
        controls.press("a")
        eventually(lambda: self.state()["layout"] == "gallery" and self.state()["overview_incoming_only"])
        click(self.state()["presentation"]["dismiss_incoming"])
        eventually(lambda: not self.state()["incoming"] and self.state()["active"] == 0)
        self.assertEqual(tiles(), [])
        self.assertEqual(len(self.state()["entries"]), 8)
        capture("incoming-gallery-empty")

        # Ctrl+Shift+T recovers the dismissed notifications and restores Incoming Gallery.
        controls.chord("Control_L", "Shift_L", "t")
        eventually(lambda: len(self.state()["incoming"]) == 6 and self.state()["active"] == 1)
        self.assertEqual(tiles(), ["inc-1", "inc-2", "inc-3", "inc-4", "inc-5", "inc-6"])
        self.assertEqual(self.state()["selected"], "inc-1")
        self.assertTrue(self.state()["presentation"]["dismiss_incoming"]["visible"])

    def test_undo_close_recovers_close_all_partial_close_and_dismissed_notifications(self):
        self.rpc({"method": "add", "entry": {"id": "mine", "path": self.image("mine"), "project": "base"}})
        self.viewer.show("mine")
        eventually(lambda: self.viewer.row("mine")["active"])
        controls = XInput(self.rpc)
        self.addCleanup(controls.close)

        def send(name, project="batch"):
            self.rpc({"method": "add", "agent": True, "entry": {"id": name, "path": self.image(name), "project": project}})

        def click(box):
            controls.click(box["x"] + box["width"] // 2, box["y"] + box["height"] // 2)

        send("first")
        send("second")
        send("third", "other")
        self.rpc({"method": "compare", "agent": True, "ids": ["first", "second"]})
        self.rpc({"method": "layout", "agent": True, "layout": "gallery", "project_filter": "batch"})
        original_incoming = self.state()["incoming"]
        self.assertEqual(len(original_incoming), 5)

        # Close All removes all previews and prunes all notifications; Undo Close restores both together.
        self.rpc({"method": "close_all"})
        self.assertEqual(self.state()["entries"], [])
        self.assertEqual(self.state()["incoming"], [])
        controls.chord("Control_L", "Shift_L", "t")
        eventually(lambda: len(self.state()["entries"]) == 4 and self.state()["incoming"] == original_incoming)
        self.assertEqual(self.state()["selected"], "mine")

        # Partial close prunes only notices referencing the closed preview; Undo Close restores them
        # in exact relative order behind any newer arrival.
        self.rpc({"method": "remove", "id": "second"})
        self.assertTrue(all(n.get("id") != "second" and "second" not in n.get("ids", []) for n in self.state()["incoming"]))
        send("arrived-later")
        expected_after_reopen = [{"method": "zoom", "id": "arrived-later"}] + original_incoming
        reopened = self.rpc({"method": "reopen"})
        self.assertEqual(reopened["ids"], ["second"])
        self.assertEqual(self.state()["incoming"], expected_after_reopen)

        # Menu Dismiss all preserves arrivals that landed while the menu was open,
        # and Ctrl+Shift+T restores the dismissed notices behind that arrival without changing the view.
        self.rpc({"method": "zoom", "id": "mine"})
        eventually(lambda: self.state()["selected"] == "mine" and self.viewer.row("mine")["active"])
        click(self.state()["presentation"]["incoming_button"])
        eventually(lambda: self.state()["options_open"])
        send("arrived-in-menu")
        controls.press("d")
        eventually(lambda: self.state()["incoming"] == [{"method": "zoom", "id": "arrived-in-menu"}])
        self.assertEqual(self.state()["selected"], "mine")
        controls.chord("Control_L", "Shift_L", "t")
        expected_restored = [{"method": "zoom", "id": "arrived-in-menu"}] + expected_after_reopen
        eventually(lambda: self.state()["incoming"] == expected_restored)
        self.assertEqual(self.state()["selected"], "mine")
        self.assertEqual(self.state()["layout"], "single")

        # Stacked undo: Dismiss all -> Close All -> first Undo Close restores previews,
        # second Undo Close restores the previously dismissed notifications.
        click(self.state()["presentation"]["incoming_button"])
        eventually(lambda: self.state()["options_open"])
        controls.press("d")
        eventually(lambda: not self.state()["incoming"])
        self.rpc({"method": "close_all"})
        self.assertEqual(self.state()["entries"], [])
        controls.chord("Control_L", "Shift_L", "t")
        eventually(lambda: len(self.state()["entries"]) == 6)
        self.assertEqual(self.state()["incoming"], [])
        controls.chord("Control_L", "Shift_L", "t")
        eventually(lambda: self.state()["incoming"] == expected_restored)

        # In Incoming Gallery, Close All clears everything and Ctrl+Shift+T brings back both
        # previews and incoming notifications so the gallery repopulates immediately.
        self.rpc({"method": "layout", "layout": "gallery", "overview_incoming_only": True, "group_projects": False, "project_filter": ""})
        eventually(lambda: self.state()["layout"] == "gallery" and self.state()["overview_incoming_only"] and self.state()["active"] == 1)
        gallery_selected = self.state()["selected"]
        gallery_tiles = [t["id"] for t in self.state()["presentation"]["overview"]["tiles"]]
        self.rpc({"method": "close_all"})
        eventually(lambda: not self.state()["entries"] and not self.state()["incoming"] and self.state()["active"] == 0)
        controls.chord("Control_L", "Shift_L", "t")
        eventually(lambda: self.state()["incoming"] == expected_restored and self.state()["active"] == 1)
        self.assertEqual(self.state()["selected"], gallery_selected)
        self.assertEqual([t["id"] for t in self.state()["presentation"]["overview"]["tiles"]], gallery_tiles)


if __name__ == "__main__":
    unittest.main()

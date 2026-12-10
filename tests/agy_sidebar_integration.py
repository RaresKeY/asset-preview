"""Private desktop check for exact agy routing, transcript updates and explicit Send."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import unittest
from unittest.mock import patch

import files_integration
from integration import XInput, eventually


class AgySidebar(unittest.TestCase):
    def test_watch_and_send(self):
        viewer = files_integration.FilesIntegration()
        viewer.setUp()
        self.addCleanup(viewer.doCleanups)
        viewer.stop()
        root = viewer.root
        helper = root / "agy"
        helper.write_text(f"#!{sys.executable}\n" + """
import json, os, sys
from pathlib import Path
assert sys.argv[1:3] == ["agentapi", "send-message"]
assert os.environ["ANTIGRAVITY_CSRF_TOKEN"] == "private-test-token"
recipient, text = sys.argv[3:]
assert recipient == os.environ["ANTIGRAVITY_CONVERSATION_ID"]
with Path(__file__).with_suffix(".calls").open("a") as out:
    print(json.dumps([recipient, text]), file=out)
print(json.dumps({"response": {"sendMessage": {"recipientId": recipient, "content": text}}}))
""")
        helper.chmod(0o700)
        viewer.environment.update(HOME=str(root), PATH=str(root)+os.pathsep+os.environ["PATH"], QT_XCB_NO_XI2="1")
        viewer.start()
        first = "00000000-0000-4000-8000-000000000001"
        second = "00000000-0000-4000-8000-000000000002"
        owner = socket.socket()
        self.addCleanup(owner.close)
        owner.bind(("127.0.0.1", 0))
        owner.listen()
        owner_port = owner.getsockname()[1]
        credentials = dict(ANTIGRAVITY_LS_ADDRESS=f"localhost:{owner_port}", ANTIGRAVITY_CSRF_TOKEN="private-test-token")
        for identifier, conversation in (("first", first), ("second", second)):
            asset = root / (identifier + ".txt")
            asset.write_text(identifier)
            with patch.dict(viewer.environment, credentials, ANTIGRAVITY_CONVERSATION_ID=conversation):
                viewer.cli("add", asset, "--id", identifier)
            self.assertEqual(viewer.row(identifier)["agy"], {"conversation_id": conversation})
        self.assertNotIn("private-test-token", json.dumps(viewer.rpc({"method": "list"})))
        self.assertNotIn(b"private-test-token", b"".join(p.read_bytes() for p in viewer.state.glob("*") if p.is_file()))
        viewer.show("first")
        viewer.rpc({"method": "agent", "action": "open"})
        presentation = lambda: viewer.rpc({"method": "list"})["presentation"]
        def sidebar():
            return presentation()["agent"]
        def step(text):
            return json.dumps({"type": "PLANNER_RESPONSE", "content": text}) + "\n"
        transcript = root / ".gemini/antigravity-cli/brain" / first / ".system_generated/logs/transcript.jsonl"
        transcript.parent.mkdir(parents=True)
        transcript.write_text(step("one"))
        eventually(lambda: sidebar()["transcript_steps"] == 1)
        candidate = transcript.with_suffix(".updated")
        inbox = {"type": "SYSTEM_MESSAGE", "content": "Event\n<SYSTEM_MESSAGE>\n[Message] sender=system content=hello\n</SYSTEM_MESSAGE>"}
        candidate.write_text(step("one") + json.dumps(inbox) + "\n" + step("two"))
        candidate.replace(transcript)
        eventually(lambda: sidebar()["transcript_steps"] == 3)
        controls = XInput(viewer.rpc)
        self.addCleanup(controls.close)
        def click(control):
            box = presentation()["reference_controls"][control]
            controls.click(box["x"]+box["width"]//2, box["y"]+box["height"]//2)
        click("agyDraft")
        for ch in "first": controls.press(ch)
        viewer.rpc({"method": "select", "id": "second"})
        self.assertEqual(sidebar()["thread_id"], first)
        click("codexReconnect")
        eventually(lambda: sidebar()["thread_id"] == second)
        viewer.rpc({"method": "select", "id": "first"})
        click("codexReconnect")
        eventually(lambda: sidebar()["thread_id"] == first)
        viewer.rpc({"method": "agent", "action": "collapse"})
        viewer.rpc({"method": "agent", "action": "open"})
        calls = helper.with_suffix(".calls")
        self.assertFalse(calls.exists())
        click("agySend")
        eventually(lambda: calls.exists() and calls.read_text().strip())
        self.assertEqual(json.loads(calls.read_text()), [first, "first"])
        eventually(lambda: not presentation()["reference_controls"]["agySend"]["enabled"])
        # Rotating the listener on the same port invalidates its old capability.
        owner.close()
        with socket.socket() as replacement:
            replacement.bind(("127.0.0.1", owner_port))
            replacement.listen()
            click("agyDraft")
            controls.press("x")
            click("agySend")
            viewer.stop()
        self.assertEqual(len(calls.read_text().splitlines()), 1)


if __name__ == "__main__":
    renderer = subprocess.check_output(["glxinfo", "-B"], text=True)
    renderer = next(line for line in renderer.splitlines() if "OpenGL renderer string" in line)
    print(renderer, flush=True)
    assert not any(word in renderer.lower() for word in ("llvmpipe", "softpipe", "software"))
    unittest.main(verbosity=2)

# SPDX-License-Identifier: Apache-2.0
"""The review runner's watchdog and report handling, with a fake codex."""

import os
import shutil
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))

from imce_os.model import StateError  # noqa: E402
from imce_os.review import Watchdog, run_review  # noqa: E402

# Writes a session file and the report named by -o, as codex does; MODE
# "silent" starts no session, "stalls" starts one that never grows,
# "unfinished" omits the VERDICT line.
FAKE_CODEX = """#!/usr/bin/env python3
import os, sys, time
from pathlib import Path
mode = os.environ["FAKE_MODE"]
if mode == "silent":
    time.sleep(60)
session = Path(os.environ["FAKE_SESSIONS"]) / "2026/12/11/rollout-x.jsonl"
session.parent.mkdir(parents=True, exist_ok=True)
session.write_text("{}\\n")
sys.stderr.write("progress\\n" * 50000)  # more than a pipe holds
if mode == "stalls":
    time.sleep(60)
out = Path(sys.argv[sys.argv.index("-o") + 1])
root = sys.argv[sys.argv.index("-C") + 1]
verdict = "" if mode == "unfinished" else "VERDICT: accept\\n"
out.write_text(f"SUBJECT: abc\\n\\nChecked {root}/cmake and {Path.home()}/x.\\n\\n{verdict}")
"""


class ReviewTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        self.codex = self.tmp / "codex"
        self.codex.write_text(FAKE_CODEX)
        self.codex.chmod(0o755)
        self.sessions = self.tmp / "sessions"
        os.environ["FAKE_SESSIONS"] = str(self.sessions)
        self.root = self.tmp / "repo"
        self.root.mkdir()
        self.out = self.root / "review.md"
        self.watchdog = Watchdog(start=1, idle=1, total=5, retries=1, poll=0.1)

    def review(self, mode: str) -> tuple[str, int]:
        os.environ["FAKE_MODE"] = mode
        return run_review(self.root, "prompt", self.out, codex=str(self.codex),
                          sessions=self.sessions, watchdog=self.watchdog)

    def test_report_is_finished_for_recording(self) -> None:
        verdict, _ = self.review("ok")
        self.assertEqual(verdict, "VERDICT: accept")
        lines = self.out.read_text().splitlines()
        self.assertEqual(lines[0], "SUBJECT: abc")
        self.assertTrue(lines[2].startswith("Reviewer: codex"))
        self.assertIn("Checked <repo>/cmake and <home>/x.", lines)

    def test_stalls_are_stopped_and_retried(self) -> None:
        for mode in ("silent", "stalls"):
            with self.subTest(mode=mode):
                started = time.monotonic()
                with self.assertRaises(StateError):
                    self.review(mode)
                # Two attempts of about a second each, not two minutes.
                self.assertLess(time.monotonic() - started, 10)
                self.assertFalse(self.out.exists())

    def test_report_without_verdict_is_refused(self) -> None:
        with self.assertRaises(StateError):
            self.review("unfinished")
        self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
